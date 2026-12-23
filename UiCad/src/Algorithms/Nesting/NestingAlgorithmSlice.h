#pragma once

// 4g 批 5：套料迁移到新算法服务。
// 命令层（主线程）收参 + NestingProcessor::prepare（零件抽取/轮廓深拷贝）；
// compute 在工作线程求解；完成回调在主线程做排版预览确认并落库
// （预览需要用户交互，不放进 applier）。

#include <QString>
#include <QWidget>

#include <atomic>
#include <functional>
#include <memory>

#include "UiShell/Contract/AlgorithmTypes.h"
#include "UiCad/Algorithms.h"

#include "Algorithm/NestingProcessor.h"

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
inline constexpr char kNestingAlgorithmId[] = "2d.nesting";

// 本次运行的求解器状态：prepare 在主线程，compute 在工作线程，apply 在完成回调。
class NestingRunPayload final : public AA::AlgorithmPayload
{
public:
    std::shared_ptr<NestingProcessor> processor;
    std::atomic<bool> cancelFlag{ false };
};

AA::AlgorithmResult computeNesting(const AA::AlgorithmRequest& request,
    const CadUi::AlgorithmComputeContext& context);

// preCollectedParams 非空时跳过参数对话框（编程式入口/测试用）。
bool runNestingOperation(CadUi::IAlgorithmHost& host, Eg::SceneManager* scene, SceneEditService* edit,
    QWidget* parent, const QString& documentId,
    std::function<void(const AA::AlgorithmResult&)> onFinished = {},
    const Eg::NestingParameters* preCollectedParams = nullptr);

void attachNestingAlgorithm(CadUi::Services& services);
} // namespace CadUi
