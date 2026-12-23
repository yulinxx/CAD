#pragma once

// 4g 批 2：布尔运算（并/交/差/异或）迁移到新算法服务。
// 命令层（主线程）收参 + 克隆快照；compute 在工作线程对克隆做布尔；
// applier 在同一事务内删除源图元并落库新图元（keepOriginal 时保留源）。

#include <QString>
#include <QWidget>

#include <functional>
#include <memory>

#include "UiShell/Contract/AlgorithmTypes.h"

#include "Engine/AprEntity/AprEntity.h"
#include "Engine/Scene/RenderSnapshot.h"
#include "Engine2D/Algorithm/Boolean/BooleanParameters.h"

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
inline constexpr char kBooleanAlgorithmId[] = "2d.boolean";

// 主线程快照：克隆图元（只读）+ 源 id + 已定的参数。
class BooleanInputPayload final : public AA::AlgorithmPayload
{
public:
    Eg::SceneSnapshot snapshot;
    std::vector<Eg::EntityId> sourceIds;
    int op = 0;
    int fillRule = 0;
    bool keepOriginal = false;
};

// 纯计算：对快照克隆做布尔，产出纯值批次（keepOriginal=false 时附带删除源 id）。
AA::AlgorithmResult computeBoolean(const AA::AlgorithmRequest& request);

// 命令层入口：校验选择 → 收参 → 快照 → 经进度宿主提交。返回是否已受理（取消算已处理）。
bool runBooleanOperation(CadUi::IAlgorithmHost& host, Eg::SceneManager* scene, QWidget* parent,
    const QString& documentId, int opValue,
    std::function<void(const AA::AlgorithmResult&)> onFinished = {});

// 注册纯计算。
void attachBooleanAlgorithm(CadUi::Services& services);
} // namespace CadUi
