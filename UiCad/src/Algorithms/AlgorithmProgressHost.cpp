#include "AlgorithmProgressHost.h"

#include <QObject>
#include <QPointer>

#include "UI/Dlg/ProgressDialog.h"
#include "UI/Interaction/UiInteractionGate.h"
#include "UI/Progress/ProgressTracker.h"

namespace CadUi
{
namespace
{
// 跨异步边界的状态：对话框只经 QPointer 访问，交互锁随完成析构。
struct RunState
{
    QPointer<ProgressDialog> dialog;
    std::shared_ptr<UiInteractionGate::GateLock> gateLock;
    std::function<void(const AA::AlgorithmResult&)> onFinished;
};
} // namespace

std::shared_ptr<AA::IAlgorithmTask> AlgorithmProgressHost::submit(
    AA::IAlgorithmService& service,
    const AA::AlgorithmRequest& request,
    const QString& title,
    QWidget* parent,
    std::function<void(const AA::AlgorithmResult&)> onFinished,
    bool blockMainUi)
{
    // 重入保护：已有算法持有界面锁时拒绝启动（与旧服务一致）。
    if (UiInteractionGate::instance().isLocked())
    {
        AA::AlgorithmResult result;
        result.taskId = request.taskId;
        result.state = AA::AlgorithmState::Failed;
        result.errorCode = QStringLiteral("UiBusy");
        result.errorMessage = QStringLiteral("Another operation is running.");
        if (onFinished)
            onFinished(result);
        return {};
    }

    auto tracker = std::make_shared<ProgressTracker>();
    // 必须有当前阶段，updateStage 才会生效；begin() 让耗时从提交开始累计。
    const std::string stageName = title.toStdString();
    tracker->addStage(stageName, 1.0, 100.0);
    tracker->begin();
    tracker->beginStage(0, stageName);

    auto state = std::make_shared<RunState>();
    state->onFinished = std::move(onFinished);
    // 交互锁：全程持有，完成回调里释放（与落库收尾无关地保证恢复）。
    if (blockMainUi)
    {
        state->gateLock = std::make_shared<UiInteractionGate::GateLock>(UiInteractionGate::instance());
    }

    auto* dialog = new ProgressDialog(tracker, title, parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setCancelable(true);
    state->dialog = dialog;

    // 工作线程只写 tracker（内部全程加锁），禁止触碰任何 QWidget。
    // 进度宿主走外部驱动模式：对话框不自建线程，只负责显示进度与把取消写入 tracker。
    auto task = service.submit(request,
        [tracker](const AA::AlgorithmProgress& progress) {
            tracker->updateStage(static_cast<double>(progress.percent), progress.stage.toStdString());
        },
        [tracker, state](AA::AlgorithmResult result) {
            // 收尾：先停表/按结果更新状态并排定自动关闭，再释放交互锁并回调。
            // 对话框可能已被父窗口/用户提前销毁，这里只经 QPointer 访问。
            tracker->updateStage(100.0);
            const bool success = result.state == AA::AlgorithmState::Succeeded;
            if (state->dialog)
                state->dialog->finishExternalTracking(success);
            state->gateLock.reset();
            if (state->onFinished)
                state->onFinished(result);
        });

    QObject::connect(dialog, &ProgressDialog::taskCanceled, dialog, [task]() {
        if (task)
            task->cancel();
    });
    dialog->startExternalTracking(true);
    dialog->show();
    return task;
}
} // namespace CadUi
