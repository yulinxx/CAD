#pragma once

// 4g 批 3：内缩/外扩迁移到新算法服务。
// 命令层（主线程）收参 + 克隆快照；compute 在工作线程对克隆做偏移；
// applier 在同一事务内删除源图元并落库新图元（keepOriginal 时保留源）。

#include <QString>
#include <QWidget>

#include <functional>

#include "UiShell/Contract/AlgorithmTypes.h"
#include "UiCad/Algorithms.h"

#include "Engine/AprEntity/AprEntity.h"
#include "Engine/Scene/RenderSnapshot.h"
#include "Engine2D/Algorithm/Offset/OffsetParameters.h"

namespace Eg
{
class SceneManager;
}

namespace CadUi
{
class IAlgorithmHost;
class Services;
}

namespace CadUi
{
inline constexpr char kOffsetAlgorithmId[] = "2d.offset";

class OffsetInputPayload final : public AA::AlgorithmPayload
{
public:
    Eg::SceneSnapshot snapshot;
    std::vector<Eg::EntityId> sourceIds;
    Eg::OffsetParameters params;
};

// 纯计算：对快照克隆做偏移，产出纯值批次（keepOriginal=false 时附带删除源 id）。
AA::AlgorithmResult computeOffset(const AA::AlgorithmRequest& request,
    const CadUi::AlgorithmComputeContext& context);

// 命令层入口：校验选择 → 收参 → 快照 → 经进度宿主提交。返回是否已受理（取消算已处理）。
bool runOffsetOperation(CadUi::IAlgorithmHost& host, Eg::SceneManager* scene, QWidget* parent,
    const QString& documentId, std::function<void(const AA::AlgorithmResult&)> onFinished = {});

void attachOffsetAlgorithm(CadUi::Services& services);
} // namespace CadUi
