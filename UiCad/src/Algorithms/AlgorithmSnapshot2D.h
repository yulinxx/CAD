#pragma once

// 4g：主线程把选中图元克隆成跨线程只读快照。
// 等价 UI 侧 Algorithm2D::captureComputeSnapshot（源码头不对外），供 UiCad 内逐算法迁移复用。

#include <QString>

#include <vector>

#include "Engine/AprEntity/AprEntity.h"
#include "Engine/Scene/RenderSnapshot.h"
#include "Engine2D/Core/SceneManager.h"

namespace CadUi
{
struct ComputeSnapshot2D
{
    Eg::SceneSnapshot snapshot;
    std::vector<Eg::EntityId> sourceIds;

    void clear();
    // 快照中已克隆的图元（只读；工作线程可安全访问）。
    std::vector<Eg::AprEntity*> entities() const;
};

// 必须在主线程调用；失败时 error 给出原因。
bool captureComputeSnapshot2D(Eg::SceneManager* scene, const std::vector<Eg::AprEntity*>& selected,
    ComputeSnapshot2D& out, QString& error);
} // namespace CadUi
