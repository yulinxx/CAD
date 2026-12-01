/**
 * @file SceneTreeBuilder2D.cpp
 * @brief 2D 场景树构建器实现
 *
 * 从 2D 场景管理器构建场景树模型。
 */
#include "SceneTreeBuilder2D.h"

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/GroupManager.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Engine2D/AprEntity/AprGroup.h"
#include "Engine/AprEntity/AprEntity.h"
#include "Engine/AprEntity/EType.h"

#include <QObject>

namespace
{
    void visitGroupMembers(const Eg::AprGroup* group, QSet<qint64>& out)
    {
        if (!group)
        {
            return;
        }
        for (const auto* sub : group->subGroups())
        {
            visitGroupMembers(sub, out);
        }
        for (const auto* e : group->entities())
        {
            if (e)
            {
                out.insert(static_cast<qint64>(e->id));
            }
        }
    }

    // 文字群组名承载编辑元数据（"Text|APR_TXT:v1:<base64>"），直接展示是乱码。
    // 面板只显示友好名 "Text"；其余群组名照常展示。
    QString friendlyGroupName(const char* rawName)
    {
        const QString name = QString::fromUtf8(rawName ? rawName : "");
        if (name.startsWith(QStringLiteral("Text|")) || name.startsWith(QStringLiteral("APR_TXT:")))
        {
            return QObject::tr("Text");  // 文本
        }
        return name;
    }

    /// 选中 ID 直接转字符串集合：避免 getSelectedEntities() 先拷贝一份指针 vector。
    bool collectSelectedIdString2D(Eg::EntityId id, void* ctx)
    {
        static_cast<QSet<QString>*>(ctx)->insert(QString::number(static_cast<qint64>(id)));
        return true;
    }
}  // namespace

QString SceneTreeBuilder2D::typeName(Eg::EType eType)
{
    switch (eType)
    {
    case Eg::EType::POINT:
        return QObject::tr("Point");  // 点
    case Eg::EType::LINE:
        return QObject::tr("Line");  // 直线
    case Eg::EType::POLYGON:
        return QObject::tr("Polygon");  // 多边形
    case Eg::EType::ARC:
        return QObject::tr("Arc");  // 圆弧
    case Eg::EType::CIRCLE:
        return QObject::tr("Circle");  // 圆
    case Eg::EType::ELLIPSE:
        return QObject::tr("Ellipse");  // 椭圆
    case Eg::EType::BEZIER2:
        return QObject::tr("Bezier2");  // 二次贝塞尔
    case Eg::EType::BEZIER:
        return QObject::tr("Bezier");  // 贝塞尔曲线
    case Eg::EType::SPLINE:
        return QObject::tr("Spline");  // 样条
    case Eg::EType::NURBS:
        return QObject::tr("NURBS");  // NURBS
    case Eg::EType::SMARTLINE:
        return QObject::tr("SmartLine");  // 智能直线
    case Eg::EType::PATH:
        return QObject::tr("Path");  // 路径
    case Eg::EType::TEXT:
        return QObject::tr("Text");  // 文本
    case Eg::EType::BAR_CODE:
        return QObject::tr("BarCode");  // 条码
    case Eg::EType::QR_CODE:
        return QObject::tr("QRCode");  // 二维码
    case Eg::EType::IMAGE:
        return QObject::tr("Image");  // 图像
    case Eg::EType::MESH:
        return QObject::tr("Mesh");  // 网格
    case Eg::EType::GROUP:
        return QObject::tr("Group");  // 组
    case Eg::EType::UNKNOWN:
    default:
        return QObject::tr("Unknown");  // 未知
    }
}

SceneTreeTopology2D SceneTreeBuilder2D::buildTopology(Eg::SceneManager* scene)
{
    SceneTreeTopology2D topo;
    if (!scene)
    {
        return topo;
    }

    // 顶层群组只查一次：旧实现对 getTopLevelGroups() 连查三次（每次都分配一个 vector）
    const std::vector<Eg::AprGroup*> topLevelGroups = scene->groupManager().getTopLevelGroups();

    // 无群组快速路径：直接将所有图元作为顶层行，
    // 省去 QSet 构建 + 29 万次 contains 查找 + 递归遍历群组的开销。
    // 导入的文件通常没有群组结构，这条路径命中极高频。
    if (topLevelGroups.empty())
    {
        const size_t total = scene->entityCount();
        topo.topLevel.reserve(static_cast<int>(total));
        scene->forEachEntity([&topo](Eg::AprEntity* entity) {
            if (entity)
            {
                topo.topLevel.push_back({ static_cast<qint64>(entity->id), false });
            }
        });
        return topo;
    }

    // 收集所有已入群组的图元 ID，避免在顶层重复列出
    QSet<qint64> groupedIds;
    for (auto* group : topLevelGroups)
    {
        visitGroupMembers(group, groupedIds);
    }

    topo.topLevel.reserve(static_cast<int>(groupedIds.size()) + static_cast<int>(topLevelGroups.size()));

    // 顶层群组
    for (auto* group : topLevelGroups)
    {
        if (group)
        {
            topo.topLevel.push_back({ static_cast<qint64>(group->id), true });
        }
    }

    // 未入群组的图元作为顶层行。
    // 直接遍历容器，不走 getAllEntities()：后者会先拷贝一份全部图元指针的 vector，
    // 万级场景下这次拷贝比遍历本身还贵。
    scene->forEachEntity([&topo, &groupedIds](Eg::AprEntity* entity) {
        if (!entity || groupedIds.contains(static_cast<qint64>(entity->id)))
        {
            return;
        }
        topo.topLevel.push_back({ static_cast<qint64>(entity->id), false });
    });

    return topo;
}

QVector<SceneTreeRow2D> SceneTreeBuilder2D::groupMembers(Eg::SceneManager* scene, qint64 groupId)
{
    QVector<SceneTreeRow2D> out;
    if (!scene)
    {
        return out;
    }

    auto* group = scene->groupManager().findGroup(static_cast<Eg::EntityId>(groupId));
    if (!group)
    {
        return out;
    }

    for (auto* sub : group->subGroups())
    {
        if (sub)
        {
            out.push_back({ static_cast<qint64>(sub->id), true });
        }
    }

    for (auto* e : group->entities())
    {
        if (e)
        {
            out.push_back({ static_cast<qint64>(e->id), false });
        }
    }
    return out;
}

SceneTreeRowMeta2D SceneTreeBuilder2D::rowMeta(Eg::SceneManager* scene, LayerManager* layers, const SceneTreeRow2D& row)
{
    SceneTreeRowMeta2D meta;
    if (!scene)
    {
        return meta;
    }

    if (row.isGroup)
    {
        meta.typeName = typeName(Eg::EType::GROUP);
        meta.displayName = meta.typeName;
        if (auto* group = scene->groupManager().findGroup(static_cast<Eg::EntityId>(row.id)))
        {
            if (group->name() && *group->name())
            {
                meta.displayName = friendlyGroupName(group->name());
            }

            // 群组行状态由成员派生：显隐=全员可见（含所在图层），锁定=任一成员/图层锁定。
            // 之前恒为 visible=true，导致隐藏成员/锁定层在树上完全看不出来。
            bool any = false;
            bool allVisible = true;
            bool anyLocked = false;
            bool allSelected = true;
            for (Eg::AprEntity* member : group->flatten())
            {
                if (!member)
                {
                    continue;
                }
                any = true;
                const int layerId = layers ? layers->getEntityLayer(member) : member->layerId();
                const bool layerVisible = !layers || layers->isLayerVisible(layerId);
                allVisible = allVisible && member->visible() && layerVisible;
                anyLocked = anyLocked || member->locked() || (layers && layers->isLayerLocked(layerId));
                allSelected = allSelected && member->selected();
            }
            meta.visible = any ? allVisible : true;
            meta.locked = anyLocked;
            meta.selected = any && allSelected;
        }
        return meta;
    }

    auto* entity = scene->findEntityById(static_cast<Eg::EntityId>(row.id));
    if (!entity)
    {
        return meta;
    }
    meta.typeName = typeName(entity->eType);
    meta.displayName = (entity->name() && *entity->name()) ? QString::fromUtf8(entity->name()) : meta.typeName;
    meta.visible = entity->visible();
    meta.locked = entity->locked();
    meta.selected = entity->selected();

    if (layers)
        meta.layerName = QString::fromStdString(layers->layerName(layers->getEntityLayer(entity)));

    return meta;
}

QSet<QString> SceneTreeBuilder2D::selectedIds(Eg::SceneManager* scene)
{
    QSet<QString> ids;
    if (!scene)
    {
        return ids;
    }

    scene->forEachSelectedEntityId(&collectSelectedIdString2D, &ids);
    return ids;
}