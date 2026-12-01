/**
 * @file GroupPersistenceTests.cpp
 * @brief 群组持久化闭环测试：AprSerializer ↔ .apr ↔ NativeExportWriter / ImportService。
 *
 * 背景：AprDocument.proto 与 AprSerializer 都带 groups 表（id / name / parentGroupId /
 * entityIds / subGroupIds），ImportService 也能把群组还原进 GroupManager。本文件锁定
 * 三件事：
 *   1. 序列化层自身能完整往返嵌套群组；
 *   2. 打开门 .apr 时，导入链能把群组树与成员归属还原进场景；
 *   3. 生产保存路径（NativeExportWriter）必须把当前文档的群组写进文件。
 *
 * 第 3 条是端到端最容易断的一环：导出侧只有图元与图层/Profile 快照入口。
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include <QTemporaryDir>

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/SceneWriteGateway.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Edit/UndoRedoManager.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Engine2D/AprEntity/AprGroup.h"
#include "Engine2D/AprEntity/AprLine.h"

#include "FileIO/AprDocument.h"
#include "FileIO/AprSerializer.h"
#include "FileIO/Parsers/NativeParser.h"
#include "Internal/AprDocumentData.h"

#include "Export/ExportContext.h"
#include "Export/Writers/NativeExportWriter.h"
#include "Import/ImportDispatcher.h"
#include "Import/ImportService.h"
#include "Import/Readers/NativeImportReader.h"

#include "UI/Services/SelectionService.h"

namespace GroupPersistenceTest
{
    std::unique_ptr<Eg::AprLine> gpMakeLine(Eg::EntityId id, double x)
    {
        auto line = std::make_unique<Eg::AprLine>();
        line->id = id;
        line->setPointVector({ Ut::Vec2d(x, 0.0), Ut::Vec2d(x + 10.0, 10.0) });
        return line;
    }

    /// 写一份带「Text → Char」两层群组的 .apr，成员为两个图元。
    /// 直接填 AprDocumentData 是 FileIO 测试的既有做法（公开头不暴露 groups 写入入口）。
    bool gpWriteArchiveWithNestedGroups(const QString& path)
    {
        Fio::AprDocument doc;
        doc.addEntity(gpMakeLine(501, 0.0).release());
        doc.addEntity(gpMakeLine(502, 100.0).release());

        Fio::AprDocumentData& data = Fio::syDocumentData(doc);

        Fio::GroupInfo child;
        child.id = 901;
        child.name = "Char";
        child.parentGroupId = 900;
        child.entityIds = { 501, 502 };
        data.groups.push_back(child);

        Fio::GroupInfo root;
        root.id = 900;
        root.name = "Text";
        root.subGroupIds = { 901 };
        data.groups.push_back(root);

        Fio::AprSerializer serializer;
        return serializer.saveToFile(path.toUtf8().constData(), doc, false, Fio::FileFormat::Native).success;
    }

    ImportResult gpImport(const QString& path, Eg::SceneManager& scene, LayerManager& layers)
    {
        ImportDispatcher dispatcher;
        dispatcher.registerReader(std::make_unique<NativeImportReader>());

        UndoRedoManager undo(&scene);
        SceneEditService editService(&scene, &undo);
        editService.setLayerManager(&layers);

        ImportService service;
        service.setDispatcher(&dispatcher);
        service.setSceneManager(&scene);
        service.setLayerManager(&layers);
        service.setEditService(&editService);

        ImportContext context;
        context.sourcePath = path;
        context.preserveLayers = true;

        ImportOptions options;
        options.autoFit = false;
        options.autoCenter = false;
        options.autoSwitchWorkbench = false;
        options.importAsNewDocument = true;

        return service.importWithContext(context, options);
    }
}  // namespace GroupPersistenceTest

using namespace GroupPersistenceTest;

// ---------------------------------------------------------------------------
// 1. 序列化层
// ---------------------------------------------------------------------------

TEST(GroupPersistenceTest, SerializerRoundTripPreservesNestedGroups)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("groups.apr"));
    ASSERT_TRUE(gpWriteArchiveWithNestedGroups(path));

    Fio::NativeParser parser(Fio::FileFormat::Native);
    Fio::AprDocument reloaded;
    const auto parseResult = parser.parseDocument(path.toUtf8().constData(), reloaded);
    ASSERT_TRUE(parseResult.success) << parseResult.errorMessage;

    ASSERT_EQ(reloaded.groupCount(), 2u);

    bool foundChild = false;
    bool foundRoot = false;
    for (size_t i = 0; i < reloaded.groupCount(); ++i)
    {
        Fio::AprGroupInfo info;
        ASSERT_TRUE(reloaded.getGroupAt(i, info));
        if (info.id == 901)
        {
            foundChild = true;
            EXPECT_STREQ(info.name, "Char");
            EXPECT_EQ(info.parentGroupId, 900u);
        }
        else if (info.id == 900)
        {
            foundRoot = true;
            EXPECT_STREQ(info.name, "Text");
            EXPECT_EQ(info.parentGroupId, 0u);
        }
    }
    EXPECT_TRUE(foundChild);
    EXPECT_TRUE(foundRoot);

    // 图元 → 群组反查只记录最直接所属组
    EXPECT_EQ(reloaded.entityGroupId(501), 901u);
    EXPECT_EQ(reloaded.entityGroupId(502), 901u);
    EXPECT_EQ(reloaded.entityGroupId(999), 0u);
}

// ---------------------------------------------------------------------------
// 2. 导入链
// ---------------------------------------------------------------------------

TEST(GroupPersistenceTest, NativeImportRestoresNestedGroupsIntoScene)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("groups.apr"));
    ASSERT_TRUE(gpWriteArchiveWithNestedGroups(path));

    Eg::SceneManager scene;
    LayerManager layers(&scene);
    const ImportResult result = gpImport(path, scene, layers);
    ASSERT_TRUE(result.success) << result.message.toStdString();
    ASSERT_EQ(scene.getEntityCount(), 2u);

    Eg::GroupManager& groups = scene.groupManager();
    ASSERT_EQ(groups.groupCount(), 2u);

    Eg::AprGroup* root = nullptr;
    for (Eg::AprGroup* top : groups.getTopLevelGroups())
    {
        if (top && top->nameStr() == "Text")
        {
            root = top;
            break;
        }
    }
    ASSERT_NE(root, nullptr) << "top-level group name must survive import";
    ASSERT_EQ(root->subGroups().size(), 1u);
    Eg::AprGroup* child = root->subGroups().front();
    ASSERT_NE(child, nullptr);
    EXPECT_EQ(child->nameStr(), "Char");
    EXPECT_EQ(root->flatten().size(), 2u);

    // 每个导入图元都应挂在子组上；群组 id 由运行时重新分配，不能与图元 id 撞号
    for (Eg::AprEntity* entity : scene.getAllEntities())
    {
        ASSERT_NE(entity->group(), nullptr);
        EXPECT_EQ(groups.findTopLevelGroup(entity), root);
    }
    EXPECT_NE(root->id, scene.getAllEntities()[0]->id);
    EXPECT_NE(child->id, scene.getAllEntities()[1]->id);
}

// 场景树群组行用的是群组 id，不是图元 id；选择入口必须把群组展开成成员，
// 否则点群组行会查不到图元并把选择集清空。
TEST(GroupPersistenceTest, SceneTreeGroupIdSelectsAllMembers)
{
    Eg::SceneManager scene;
    ASSERT_TRUE(Eg::SceneWriteGateway::insertEntityPreserveId(scene, gpMakeLine(801, 0.0)));
    ASSERT_TRUE(Eg::SceneWriteGateway::insertEntityPreserveId(scene, gpMakeLine(802, 20.0)));

    Eg::AprEntity* a = scene.findAprEntityById(801);
    Eg::AprEntity* b = scene.findAprEntityById(802);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    Eg::AprGroup* group = scene.groupManager().createGroup({ a, b }, "TreeGroup");
    ASSERT_NE(group, nullptr);

    SelectionService selection(&scene);
    const std::string groupId = std::to_string(group->id);
    const char* ids[] = { groupId.c_str() };
    selection.selectMultiple(ids, 1);

    EXPECT_EQ(scene.getSelectedEntities().size(), 2u);
    EXPECT_TRUE(a->selected());
    EXPECT_TRUE(b->selected());

    // 混传群组 id 与成员 id 不得重复选择
    const char* mixed[] = { groupId.c_str(), "801" };
    selection.selectMultiple(mixed, 2);
    EXPECT_EQ(scene.getSelectedEntities().size(), 2u);
}

// 回归：保存路径曾只写图元 + 图层/Profile 快照，不填 groups，导致重开丢组。
// 这里锁死生产导出必须把当前场景的群组表写进 .apr。
TEST(GroupPersistenceTest, ProductionNativeExportWritesGroupTable)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("exported.apr"));

    Eg::SceneManager scene;
    ASSERT_TRUE(Eg::SceneWriteGateway::insertEntityPreserveId(scene, gpMakeLine(701, 0.0)));
    ASSERT_TRUE(Eg::SceneWriteGateway::insertEntityPreserveId(scene, gpMakeLine(702, 50.0)));

    Eg::AprEntity* a = scene.findAprEntityById(701);
    Eg::AprEntity* b = scene.findAprEntityById(702);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    Eg::AprGroup* group = scene.groupManager().createGroup({ a, b }, "SavedGroup");
    ASSERT_NE(group, nullptr);

    ExportContext context;
    context.targetPath = path;
    context.format = Fio::FileFormat::Native;
    context.sceneManager = &scene;  // 生产导出走「借用场景图元」路径

    Fio::VecAprEntityPtr noClones;
    NativeExportWriter writer;
    const ExportResult exportResult = writer.write(context, noClones);
    ASSERT_TRUE(exportResult.success) << exportResult.message.toStdString();

    Fio::NativeParser parser(Fio::FileFormat::Native);
    Fio::AprDocument reloaded;
    const auto parseResult = parser.parseDocument(path.toUtf8().constData(), reloaded);
    ASSERT_TRUE(parseResult.success) << parseResult.errorMessage;

    // 保存后重开必须仍有群组，否则文字编辑/组选择结构在重开文件后全部失效
    ASSERT_EQ(reloaded.groupCount(), 1u);
    Fio::AprGroupInfo info;
    ASSERT_TRUE(reloaded.getGroupAt(0, info));
    EXPECT_STREQ(info.name, group->name());
    EXPECT_EQ(reloaded.entityGroupId(701), info.id);
    EXPECT_EQ(reloaded.entityGroupId(702), info.id);
}
