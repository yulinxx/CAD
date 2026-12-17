/**
 * @file SceneRefreshVisibilityPolicy.h
 * @brief 2D 刷新可见性判定：哪些图元应进入几何层 / 可被“选中隐藏本体”替代。
 *
 * 从 SceneRefreshCoordinator 抽出，保持纯判定逻辑（无 Qt 定时器/调度状态），
 * 便于独立测试与复用。
 */
#pragma once

#include <cstdint>
#include <unordered_set>

#include "Engine/AprEntity/AprEntity.h"
#include "Engine2D/AprEntity/AprGroup.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Render/SelectionOutlineBuilder.h"
#include "Engine/Layer/AprLayer.h"
#include "UI2D/Option/TextGroupNaming.h"
#include "Ut/BBox2d.h"

#include <QString>

namespace UiCad
{
    class SceneRefreshVisibilityPolicy
    {
    public:
        /// 图元是否属于某个文字块（顶层群组名带 Text 元数据，或旧版纯 "Text" 命名）。
        static bool isInsideTextGroup(const Eg::AprEntity* entity)
        {
            const Eg::AprGroup* group = entity != nullptr ? entity->group() : nullptr;
            if (group == nullptr)
            {
                return false;
            }
            while (group->parentGroup() != nullptr)
            {
                group = group->parentGroup();
            }
            return UiText::isTextGroupName(QString::fromStdString(group->nameStr()));
        }

        /// 选中本体是否允许隐藏（由虚线轮廓替代视觉）。
        static bool canHideSelectedBody(const Eg::AprEntity* entity)
        {
            if (!entity)
            {
                return false;
            }
            // 文字块虽然是 SMARTLINE（类型门槛放行），但一整块的视觉就是这些轮廓折线本身：
            // 本体摘掉后只剩 1px 虚线，字号一正常看过去就是「文字消失了」。
            if (isInsideTextGroup(entity))
            {
                return false;
            }
            return Eg::SelectionOutlineBuilder::supportsSelectionOutline(entity);
        }

        /// 单个图元是否应出现在几何层（可见、图层可见、包围盒有效、未被选中隐藏）。
        static bool isDesiredOnGeometryLayer(const Eg::AprEntity* e,
            bool hideSelected,
            const std::unordered_set<uint64_t>& selectedIds)
        {
            if (!e || !e->visible() || !e->isValid())
            {
                return false;
            }
            const Eg::AprLayer* layer = e->layer();
            if (!layer || !layer->isVisible())
            {
                return false;
            }
            if (!e->getBbox().isValid())
            {
                return false;
            }
            if (hideSelected && selectedIds.count(static_cast<uint64_t>(e->id)))
            {
                return !canHideSelectedBody(e);
            }
            return true;
        }

        /// 收集 box 内所有应上几何层的图元 ID：RTree 范围查询 O(log n + k) + 统一判据。
        static void collectDesiredGeometryIds(const Eg::SceneManager* sceneManager,
            const Ut::BBox2d& box,
            bool hideSelected,
            const std::unordered_set<uint64_t>& selectedIds,
            std::unordered_set<uint64_t>& out)
        {
            if (!sceneManager)
            {
                return;
            }
            const Eg::VecAprEntityPtr candidates = sceneManager->queryByBox(box, /*containedOnly=*/false);
            out.reserve(out.size() + candidates.size());
            for (Eg::AprEntity* e : candidates)
            {
                if (isDesiredOnGeometryLayer(e, hideSelected, selectedIds))
                {
                    out.insert(static_cast<uint64_t>(e->id));
                }
            }
        }
    };
}  // namespace UiCad
