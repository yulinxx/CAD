/**
 * @file LayerPersistenceTests.cpp
 * @brief 图层文档属性与显示顺序的 .apr 端到端持久化测试。
 *
 * 既有 NativeImportLayerRestoreTests 覆盖「图元落到哪个层」，本文件补齐：
 *   1. 显隐 / 锁定 / 填充 / 名称 / 颜色 / 输出 开关能否原样往返；
 *   2. 图层面板显示顺序（LayerManager::getAllLayerIds）按文件顺序还原；
 *   3. 0 号兜底矢量层缺失时自动补出且排在最前。
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include <QTemporaryDir>

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Edit/UndoRedoManager.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Engine2D/AprEntity/AprLine.h"

#include "FileIO/AprDocument.h"
#include "FileIO/AprSerializer.h"
#include "FileIO/Parsers/NativeParser.h"

#include "Import/ImportDispatcher.h"
#include "Import/ImportService.h"
#include "Import/Readers/NativeImportReader.h"

namespace LayerPersistenceTest
{
    Fio::AprLayerInfo lpMakeLayer(uint32_t id, const char* name, uint32_t argb,
        bool visible, bool locked, bool fill, bool output = true)
    {
        Fio::AprLayerInfo layer;
        layer.id = id;
        std::snprintf(layer.name, sizeof(layer.name), "%s", name);
        layer.color = argb;
        layer.visible = visible;
        layer.locked = locked;
        layer.layerType = 0;  // VECTOR
        layer.fill = fill;
        layer.fillColor = 0xFF102030;
        layer.output = output;
        return layer;
    }

    std::unique_ptr<Eg::AprLine> lpMakeLine(Eg::EntityId id, int layerId, double x)
    {
        auto line = std::make_unique<Eg::AprLine>();
        line->id = id;
        line->setLayerId(layerId);
        line->setPointVector({ Ut::Vec2d(x, 0.0), Ut::Vec2d(x + 10.0, 10.0) });
        return line;
    }

    bool lpWriteArchive(const QString& path)
    {
        Fio::AprDocument doc;
        // 文件顺序 = 期望的图层面板顺序（0 在最前）
        doc.addLayer(lpMakeLayer(0, "Layer 0", 0xFF000000, true, false, false));
        doc.addLayer(lpMakeLayer(7, "Hidden Locked", 0xFF0C2238, false, true, false));
        doc.addLayer(lpMakeLayer(3, "Engrave", 0xFF1E90FF, true, false, true));
        doc.addLayer(lpMakeLayer(5, "Output Off", 0xFF00FF00, true, false, false, false));
        doc.addEntity(lpMakeLine(601, 7, 0.0).release());
        doc.addEntity(lpMakeLine(602, 3, 50.0).release());

        Fio::AprSerializer serializer;
        return serializer.saveToFile(path.toUtf8().constData(), doc, false, Fio::FileFormat::Native).success;
    }

    ImportResult lpImport(const QString& path, Eg::SceneManager& scene, LayerManager& layers)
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
}  // namespace LayerPersistenceTest

using namespace LayerPersistenceTest;

TEST(LayerPersistenceTest, NativeOpenPreservesLayerFlagsAndDisplayOrder)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("layers.apr"));
    ASSERT_TRUE(lpWriteArchive(path));

    Eg::SceneManager scene;
    LayerManager layers(&scene);

    // 先确认文件本身确实写入了 output=false，区分「写坏」与「读丢」
    {
        Fio::NativeParser parser(Fio::FileFormat::Native);
        Fio::AprDocument raw;
        ASSERT_TRUE(parser.parseDocument(path.toUtf8().constData(), raw).success);
        bool found = false;
        for (size_t i = 0; i < raw.layerCount(); ++i)
        {
            Fio::AprLayerInfo info;
            ASSERT_TRUE(raw.getLayerAt(i, info));
            if (info.id == 5)
            {
                found = true;
                EXPECT_FALSE(info.output) << "output flag must be written to the .apr";
            }
        }
        ASSERT_TRUE(found);
    }

    const ImportResult result = lpImport(path, scene, layers);
    ASSERT_TRUE(result.success) << result.message.toStdString();

    // 显示顺序按文件顺序还原；0 号层必须存在且在最前
    const std::vector<int> expectedOrder = { 0, 7, 3, 5 };
    EXPECT_EQ(layers.getAllLayerIds(), expectedOrder);
    EXPECT_EQ(layers.currentLayerId(), 0);

    ASSERT_TRUE(layers.hasLayer(7));
    EXPECT_EQ(layers.layerName(7), "Hidden Locked");
    EXPECT_FALSE(layers.isLayerVisible(7));
    EXPECT_TRUE(layers.isLayerLocked(7));
    EXPECT_TRUE(layers.layerColor(7) == Ut::Color::fromRGB255(12, 34, 56));

    ASSERT_TRUE(layers.hasLayer(3));
    EXPECT_EQ(layers.layerName(3), "Engrave");
    EXPECT_TRUE(layers.isLayerVisible(3));
    EXPECT_FALSE(layers.isLayerLocked(3));
    EXPECT_TRUE(layers.isLayerFill(3));
    EXPECT_TRUE(layers.layerFillColor(3) == Ut::Color::fromRGB255(16, 32, 48));

    ASSERT_TRUE(layers.hasLayer(5));
    EXPECT_FALSE(layers.isLayerOutput(5));

    // 图元归属不因图层属性而改变
    ASSERT_EQ(scene.getEntityCount(), 2u);
    Eg::AprEntity* onHidden = scene.findAprEntityById(601);
    Eg::AprEntity* onEngrave = scene.findAprEntityById(602);
    ASSERT_NE(onHidden, nullptr);
    ASSERT_NE(onEngrave, nullptr);
    EXPECT_EQ(layers.getEntityLayer(onHidden), 7);
    EXPECT_EQ(layers.getEntityLayer(onEngrave), 3);

    std::string problem;
    EXPECT_TRUE(layers.verifyConsistency(&problem)) << problem;
}
