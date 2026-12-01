/**
 * @file SelectionService.cpp
 * @brief 选择服务实现
 *
 * 管理图元选择状态，提供选中集的增删改查。
 */
#include "SelectionService.h"

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/GroupManager.h"
#include "Engine2D/AprEntity/AprGroup.h"
#include "Log/AprLogger.h"
#include "Engine/EntityIdUtils.h"
#include "Ut/Vec.h"

#include <string>
#include <unordered_set>

SelectionService::SelectionService(Eg::SceneManager* sceneManager)
    : m_sceneManager(sceneManager)
{
}

// ==================== POD 安全接口实现 ====================

void SelectionService::visitSelectedIds(SelectedIdVisitor visitor, void* context) const
{
    if (!m_sceneManager || !visitor)
    {
        APR_DEBUG("[SelectionService] visitSelectedIds: sceneManager or visitor is null");
        return;
    }

    auto selected = m_sceneManager->getSelectedEntities();
    for (const auto& e : selected)
    {
        // 将 EntityId 转为临时 std::string 再传 C string 给回调
        auto idStr = std::to_string(e->id);
        visitor(idStr.c_str(), context);
    }
}

bool SelectionService::isSelected(const char* id) const
{
    if (!m_sceneManager || !id)
    {
        APR_DEBUG("[SelectionService] isSelected: sceneManager or id is null");
        return false;
    }

    auto eid = Eg::parseEntityId(std::string(id));
    if (!eid)
    {
        return false;
    }

    struct FindCtx
    {
        bool found = false;
        Eg::EntityId target;
    };

    FindCtx ctx{ false, *eid };
    m_sceneManager->forEachSelectedEntityId(
        [](Eg::EntityId sid, void* rawCtx) {
            auto* data = static_cast<FindCtx*>(rawCtx);
            if (sid == data->target)
            {
                data->found = true;
                return false;  // 停止遍历
            }
            return true;
        },
        &ctx);
    return ctx.found;
}

void SelectionService::select(const char* id)
{
    if (!m_sceneManager || !id)
    {
        APR_DEBUG("[SelectionService] select: sceneManager or id is null");
        return;
    }

    auto eid = Eg::parseEntityId(std::string(id));
    if (!eid)
    {
        return;
    }

    auto* entity = m_sceneManager->findEntityById(*eid);
    if (entity)
    {
        m_sceneManager->selectEntity(entity);
    }
}

void SelectionService::selectMultiple(const char* const* ids, size_t count)
{
    if (!m_sceneManager || !ids || count == 0)
    {
        APR_DEBUG("[SelectionService] selectMultiple: sceneManager, ids, or count is invalid");
        return;
    }

    // 批量入口：收集图元后一次性批量选择（selectRange 整体替换选择集），
    // 而非循环调用 selectEntity（单选择替换语义，会导致只保留最后一个）。
    // id 可能来自场景树的行：行 id 既可能是图元，也可能是群组。群组必须展开成
    // 成员图元，否则点群组行会查不到图元、把选择集清空。
    std::vector<Eg::IEntity*> entities;
    std::unordered_set<Eg::EntityId> seen;
    auto appendEntity = [&](Eg::IEntity* entity) {
        if (entity && seen.insert(entity->getId()).second)
        {
            entities.push_back(entity);
        }
    };

    for (size_t i = 0; i < count; ++i)
    {
        if (!ids[i])
        {
            continue;
        }

        auto eid = Eg::parseEntityId(std::string(ids[i]));
        if (!eid)
        {
            continue;
        }

        if (auto* entity = m_sceneManager->findEntityById(*eid))
        {
            appendEntity(entity);
            continue;
        }

        if (Eg::AprGroup* group = m_sceneManager->groupManager().findGroup(*eid))
        {
            for (Eg::AprEntity* member : group->flatten())
            {
                appendEntity(member);
            }
        }
    }
    m_sceneManager->selectEntities(entities);
}

void SelectionService::deselect(const char* id)
{
    if (!m_sceneManager || !id)
    {
        APR_DEBUGF("[SelectionService] deselect: sceneManager or id is null, id=%s", id ? id : "(null)");
        return;
    }

    auto eid = Eg::parseEntityId(std::string(id));
    if (!eid)
    {
        APR_DEBUGF("[SelectionService] deselect: failed to parse entity id: %s", id);
        return;
    }

    APR_DEBUGF("[SelectionService] Deselect entity: %s", id);
    m_sceneManager->deselectEntity(*eid);
}

void SelectionService::clear()
{
    if (m_sceneManager)
    {
        APR_DEBUG("[SelectionService] Clearing selection");
        m_sceneManager->clearSelection();
    }
}

void SelectionService::toggle(const char* id)
{
    APR_DEBUGF("[SelectionService] Toggle selection for: %s", id ? id : "(null)");
    if (isSelected(id))
    {
        deselect(id);
    }
    else
    {
        select(id);
    }
}

// ==================== Qt 便利方法 ====================

QVector<QString> SelectionService::selectedIdsQ() const
{
    QVector<QString> result;
    visitSelectedIds(
        [](const char* id, void* ctx) {
            auto* vec = static_cast<QVector<QString>*>(ctx);
            vec->push_back(QString::fromUtf8(id));
        },
        &result);
    return result;
}

void SelectionService::selectEntity(const QString& id)
{
    auto utf8 = id.toUtf8();
    select(utf8.constData());
}

void SelectionService::setSelectedEntityId(const QString& id)
{
    if (!m_sceneManager)
    {
        return;
    }

    m_sceneManager->clearSelection();
    selectEntity(id);
}

void SelectionService::setSelectedEntityIds(const QVector<QString>& ids)
{
    if (!m_sceneManager)
    {
        return;
    }
    std::vector<Eg::IEntity*> entities;
    entities.reserve(ids.size());
    for (const QString& id : ids)
    {
        auto utf8 = id.toUtf8();
        auto eid = Eg::parseEntityId(std::string(utf8.constData()));
        if (!eid)
        {
            continue;
        }

        auto* entity = m_sceneManager->findEntityById(*eid);
        if (entity)
        {
            entities.push_back(entity);
        }
    }
    m_sceneManager->selectEntities(entities);
}

QString SelectionService::entityIdAt(const QPointF& point, double tolerance) const
{
    if (!m_sceneManager)
    {
        return {};
    }

    auto hits = m_sceneManager->queryByPoint(Ut::Vec2d(point.x(), point.y()), tolerance);
    if (hits.empty())
    {
        return {};
    }
    return QString::number(hits.front()->id);
}