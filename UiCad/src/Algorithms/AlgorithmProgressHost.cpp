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
// 跨异步边界的状态：对话框只经 QPointer 访问，交互锁随完成释构。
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
    std::function<void(const AA::AlgorithmResult&)> onFinished)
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
    auto state = std::make_shared<RunState>();
    state->onFinished = std::move(onFinished);
    // 交互锁：全程持有，完成回调里释放（与落库收尾无关地保证恢复）。
    state->gateLock = std::make_shared<UiInteractionGate::GateLock>();

    auto* dialog = new ProgressDialog(tracker, title, parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setCancelable(true);
    state->dialog = dialog;

    // 工作线程只写 tracker（内部全程加锁），禁止触碰任何 QWidget。
    auto task = service.submit(request,
        [tracker](const AA::AlgorithmProgress& progress) {
            tracker->updateStage(progress.percent, progress.stage.toStdString());
        },
        [state](AA::AlgorithmResult result) {
            if (state->dialog)
                state->dialog->close();
            state->gateLock.reset();
            if (state->onFinished)
                state->onFinished(result);
        });

    QObject::connect(dialog, &ProgressDialog::taskCanceled, dialog, [task]() {
        if (task)
            task->cancel();
    });
    dialog->show();
    return task;
}
} // namespace CadUi
