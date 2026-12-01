/**
 * @file SceneDocument2DContractTests.cpp
 * @brief SceneDocument2D 序列化格式与 id 稳定性的替换前等价契约（M3）
 *
 * 目的：场景模型替换前后跑**同一批用例**，证明外部可见契约等价。
 *   - 序列化格式：同一份确定性场景，经 AprSerializer 得到的字节哈希必须一致；
 *   - id 稳定性：保存→加载后 id 逐条保持、顺序不变、无撞号（可原 id 重新入场）；
 *   - 往返稳定：加载出的文档再序列化，字节与首次序列化完全一致。
 *
 * 旧实现存档：设 UI_SCENE_CONTRACT_UPDATE=1 运行本用例会把基准写到
 *   SCENE_DOC2D_CONTRACT_GOLDEN 指向的 JSON；默认运行只比对，不自动改写。
 */
#include <gtest/gtest.h>

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <cstdint>
#include <memory>
#include <vector>

#include "Engine/AprEntity/AprEntity.h"
#include "Engine/EntityIdGenerator.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Edit/UndoRedoManager.h"
#include "FileIO/AprDocument.h"
#include "FileIO/AprSerializer.h"
#include "UI/Documents/SceneDocument2D.h"

#ifndef SCENE_DOC2D_CONTRACT_GOLDEN
#error "SCENE_DOC2D_CONTRACT_GOLDEN must point at the archived contract JSON"
#endif

namespace
{
    // 后续测试若依赖 id 单调递增，本用例结束后必须把生成器恢复到进入前的最大值。
    class EntityIdGeneratorGuard
    {
    public:
        EntityIdGeneratorGuard()
            : m_savedMax(Eg::EntityIdGenerator::instance().getCurrentMaxId())
        {
            Eg::EntityIdGenerator::instance().reset(1);
        }

        ~EntityIdGeneratorGuard()
        {
            Eg::EntityIdGenerator::instance().setMaxId(m_savedMax);
        }

        EntityIdGeneratorGuard(const EntityIdGeneratorGuard&) = delete;
        EntityIdGeneratorGuard& operator=(const EntityIdGeneratorGuard&) = delete;

    private:
        Eg::EntityId m_savedMax = 0;
    };

    Fio::SerializeResult serializeDoc(Fio::AprSerializer& serializer, const Fio::AprDocument& doc,
        std::vector<uint8_t>& out)
    {
        Fio::BinaryBlobOut query;
        const Fio::SerializeResult queryResult = serializer.serializeToMemory(doc, &query);
        if (!queryResult.success)
        {
            return queryResult;
        }
        out.resize(query.written);
        Fio::BinaryBlobOut blobOut{ out.data(), out.size(), 0 };
        return serializer.serializeToMemory(doc, &blobOut);
    }

    Fio::SerializeResult deserializeDoc(
        Fio::AprSerializer& serializer, const std::vector<uint8_t>& data, Fio::AprDocument& doc)
    {
        Fio::BinaryBlob in{ const_cast<uint8_t*>(data.data()), data.size() };
        return serializer.deserializeFromMemory(in, doc);
    }

    struct SceneContractSample
    {
        QStringList ids;
        QVector<int> types;
        QStringList names;
        QByteArray sha256;
        qint64 byteSize = 0;
    };
}  // namespace

TEST(SceneDocument2DContractTest, SerializationFormatAndIdStability)
{
    EntityIdGeneratorGuard idGuard;

    // 共享同一个 SceneManager 的文档与编辑服务，确保创建走生产入口。
    Eg::SceneManager scene;
    UndoRedoManager undo(&scene);
    SceneEditService edit(&scene, &undo);
    SceneDocument2D document(&edit);

    // ---- 构造确定性场景（id 由生成器从 1 开始，顺序固定）----
    struct Created
    {
        QString id;
        const char* name;
    };
    QVector<Created> created;
    auto remember = [&created](const QString& id, const char* name) {
        created.append(Created{ id, name });
        return id;
    };

    remember(document.createLine(QPointF(0, 0), QPointF(100, 0)), "Contract_Line");
    remember(document.createPolyline({ QPointF(0, 10), QPointF(50, 20), QPointF(100, 10) }), "Contract_Polyline");
    remember(document.createCircle(QPointF(50, 50), 25.0), "Contract_Circle");
    remember(document.createArc(QPointF(0, 0), 30.0, 0.0, 90.0), "Contract_Arc");
    remember(document.createPolygon({ QPointF(0, 0), QPointF(10, 0), QPointF(10, 10), QPointF(0, 10) }),
        "Contract_Polygon");
    remember(document.createBezier2(QPointF(0, 0), QPointF(10, 20), QPointF(20, 0)), "Contract_Bezier2");
    remember(
        document.createBezier(QPointF(0, 0), QPointF(10, 20), QPointF(20, -20), QPointF(30, 0)), "Contract_Bezier");
    remember(document.createNurbs({ QPointF(0, 0), QPointF(10, 10), QPointF(20, 0), QPointF(30, 10) }),
        "Contract_Nurbs");
    remember(document.createSmartLine({ QPointF(0, 0), QPointF(10, 10), QPointF(20, 0) }), "Contract_SmartLine");
    remember(document.createText(QPointF(5, 5), QStringLiteral("APR"), 2.5), "Contract_Text");
    remember(document.createSpline({ QPointF(0, 0), QPointF(10, 5), QPointF(20, -5), QPointF(30, 0) }),
        "Contract_Spline");

    ASSERT_EQ(document.allEntityIdsQ().size(), created.size());
    for (const Created& item : created)
    {
        ASSERT_FALSE(item.id.isEmpty()) << "creation failed: " << item.name;
        bool ok = false;
        const Eg::EntityId eid = static_cast<Eg::EntityId>(item.id.toULongLong(&ok));
        ASSERT_TRUE(ok);
        edit.renameEntity(eid, item.name);
    }

    // ---- 序列化：借用场景里的原对象，走生产导出同一条 AprDocument 路径 ----
    Fio::AprDocument fileDoc;
    const auto all = scene.getAllEntities();
    for (const Eg::AprEntity* entity : all)
    {
        ASSERT_NE(entity, nullptr);
        fileDoc.addBorrowedEntity(entity);
    }
    // borrowed 实体不计入 entityCount（由序列化器统一输出），这里核对场景侧数量即可。
    ASSERT_EQ(scene.getEntityCount(), static_cast<size_t>(created.size()));

    Fio::AprSerializer serializer;
    std::vector<uint8_t> firstBytes;
    const Fio::SerializeResult saveResult = serializeDoc(serializer, fileDoc, firstBytes);
    ASSERT_TRUE(saveResult.success) << saveResult.errorMessage;
    ASSERT_FALSE(firstBytes.empty());

    // ---- 反序列化：id、类型、名称必须逐条保持 ----
    Fio::AprDocument loaded;
    const Fio::SerializeResult loadResult = deserializeDoc(serializer, firstBytes, loaded);
    ASSERT_TRUE(loadResult.success) << loadResult.errorMessage;
    ASSERT_EQ(loaded.entityCount(), static_cast<size_t>(created.size()));

    SceneContractSample sample;
    sample.byteSize = static_cast<qint64>(firstBytes.size());
    sample.sha256 = QCryptographicHash::hash(
        QByteArray(reinterpret_cast<const char*>(firstBytes.data()), static_cast<int>(firstBytes.size())),
        QCryptographicHash::Sha256)
                        .toHex();

    for (int i = 0; i < static_cast<int>(created.size()); ++i)
    {
        const Eg::AprEntity* entity = loaded.entityAt(static_cast<size_t>(i));
        ASSERT_NE(entity, nullptr);
        const QString loadedId = QString::number(static_cast<qint64>(entity->id));
        const QString expectedId = QString::number(created.at(i).id.toLongLong());
        ASSERT_EQ(loadedId, expectedId) << "entity order/id changed at index " << i;
        ASSERT_STREQ(entity->name() ? entity->name() : "", created.at(i).name) << "name lost at index " << i;

        sample.ids.append(expectedId);
        sample.types.append(static_cast<int>(entity->eType));
        sample.names.append(QString::fromUtf8(entity->name() ? entity->name() : ""));
    }

    // ---- 往返字节稳定：加载后的文档再序列化必须逐字节一致 ----
    std::vector<uint8_t> secondBytes;
    const Fio::SerializeResult resaveResult = serializeDoc(serializer, loaded, secondBytes);
    ASSERT_TRUE(resaveResult.success) << resaveResult.errorMessage;
    ASSERT_EQ(firstBytes, secondBytes) << "serialization is not round-trip stable";

    // ---- id 无撞号：加载出的每个 id 都能按原 id 重新入场 ----
    Eg::SceneManager restored;
    UndoRedoManager restoredUndo(&restored);
    SceneEditService restoredEdit(&restored, &restoredUndo);
    for (size_t i = 0; i < loaded.entityCount(); ++i)
    {
        Eg::AprEntity* entity = loaded.entityAt(i);
        ASSERT_NE(entity, nullptr);
        // clone() 有意另取新 id（id 是身份、不是可复制状态）；文件恢复语义要求
        // 调用方显式把 id 写回后再入场，这里模拟导入路径。
        std::unique_ptr<Eg::AprEntity> clone(entity->clone());
        ASSERT_NE(clone, nullptr);
        clone->id = entity->id;
        ASSERT_TRUE(restoredEdit.insertEntityPreserveId(std::move(clone)))
            << "id collision when reinserting id " << entity->id;
    }
    ASSERT_EQ(restored.getEntityCount(), static_cast<size_t>(created.size()));
    for (const Created& item : created)
    {
        bool ok = false;
        const Eg::EntityId eid = static_cast<Eg::EntityId>(item.id.toULongLong(&ok));
        ASSERT_TRUE(ok);
        ASSERT_NE(restored.findAprEntityById(eid), nullptr) << "entity id lost after reload: " << item.id.toStdString();
    }

    // ---- 与存档基准比对（替换前的旧实现结果）----
    const QString goldenPath = QString::fromUtf8(SCENE_DOC2D_CONTRACT_GOLDEN);
    QJsonObject actual;
    actual.insert(QStringLiteral("schemaVersion"), 1);
    actual.insert(QStringLiteral("sha256"), QString::fromLatin1(sample.sha256));
    actual.insert(QStringLiteral("byteSize"), sample.byteSize);
    QJsonArray idsArray;
    for (const QString& id : sample.ids)
        idsArray.append(id);
    actual.insert(QStringLiteral("entityIds"), idsArray);
    QJsonArray typesArray;
    for (int type : sample.types)
        typesArray.append(type);
    actual.insert(QStringLiteral("entityTypes"), typesArray);
    QJsonArray namesArray;
    for (const QString& name : sample.names)
        namesArray.append(name);
    actual.insert(QStringLiteral("entityNames"), namesArray);

    if (qEnvironmentVariableIsSet("UI_SCENE_CONTRACT_UPDATE"))
    {
        QFile out(goldenPath);
        ASSERT_TRUE(out.open(QIODevice::WriteOnly | QIODevice::Truncate)) << goldenPath.toStdString();
        out.write(QJsonDocument(actual).toJson(QJsonDocument::Indented));
        out.close();
        return;
    }

    QFile in(goldenPath);
    ASSERT_TRUE(in.open(QIODevice::ReadOnly)) << "missing contract baseline: " << goldenPath.toStdString();
    const QJsonObject expected = QJsonDocument::fromJson(in.readAll()).object();
    ASSERT_FALSE(expected.isEmpty());

    ASSERT_EQ(expected.value(QStringLiteral("sha256")).toString(), actual.value(QStringLiteral("sha256")).toString())
        << "serialization bytes changed: format contract broken";
    ASSERT_EQ(expected.value(QStringLiteral("byteSize")).toInt(), static_cast<int>(sample.byteSize));
    for (const QString& key : { QStringLiteral("entityIds"), QStringLiteral("entityTypes"), QStringLiteral("entityNames") })
    {
        ASSERT_EQ(expected.value(key).toArray(), actual.value(key).toArray()) << key.toStdString() << " changed";
    }
}
