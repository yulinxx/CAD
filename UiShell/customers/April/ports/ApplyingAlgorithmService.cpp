#include "ApplyingAlgorithmService.h"

#include <QCoreApplication>
#include <QMetaObject>
#include <QPointer>
#include <QTimer>

namespace Apr
{
    namespace
    {
        class AlgorithmTask final : public AA::IAlgorithmTask
        {
        public:
            AlgorithmTask(QString id, std::function<void()> cancelFn)
                : m_id(std::move(id)), m_cancelFn(std::move(cancelFn)) {}

            AA::AlgorithmTaskId id() const override { return m_id; }

            void cancel() override
            {
                if (m_cancelFn)
                    m_cancelFn();   // 重复取消/失效安全；不等待线程结束
            }

        private:
            QString m_id;
            std::function<void()> m_cancelFn;
        };
    }

    ApplyingAlgorithmService::ApplyingAlgorithmService(AA::IResultApplier* applier)
        : m_applier(applier)
    {
    }

    ApplyingAlgorithmService::~ApplyingAlgorithmService() = default;

    void ApplyingAlgorithmService::registerAlgorithm(const QString& algorithmId, Compute compute)
    {
        if (algorithmId.isEmpty())
            return;
        m_algorithms.insert(algorithmId, std::move(compute));
    }

    std::shared_ptr<AA::IAlgorithmTask> ApplyingAlgorithmService::submit(
        const AA::AlgorithmRequest& request,
        ProgressHandler onProgress,
        FinishedHandler onFinished)
    {
        // 参数校验（只校验；不在调用线程跑长算法）。
        AA::AlgorithmResult reject;
        reject.taskId = request.taskId;
        reject.state = AA::AlgorithmState::Failed;

        auto deliverReject = [&]() -> std::shared_ptr<AA::IAlgorithmTask> {
            reject.errorCode = QStringLiteral("rejected");
            // 恰好一次 onFinished；UI 线程；调用方可空。
            if (onFinished) onFinished(reject);
            return std::make_shared<AlgorithmTask>(request.taskId, []() {});
        };

        if (request.taskId.isEmpty())
        {
            reject.errorCode = QStringLiteral("empty_task_id");
            return deliverReject();
        }
        if (request.algorithmId.isEmpty() || !m_algorithms.contains(request.algorithmId))
        {
            reject.errorCode = QStringLiteral("unknown_algorithm");
            reject.errorMessage = QStringLiteral("algorithmId not registered");
            return deliverReject();
        }
        // 同一 taskId 同一时刻不得重复。
        if (m_activeTaskIds.contains(request.taskId) || m_pending.contains(request.taskId))
        {
            reject.errorCode = QStringLiteral("duplicate_task_id");
            return deliverReject();
        }

        auto pending = std::make_shared<Pending>();
        pending->request = request;
        pending->onFinished = std::move(onFinished);
        pending->onProgress = std::move(onProgress);
        // UI 对象已销毁丢弃回调：用 qApp 作守卫（服务侧不持有 UI 对象）。
        pending->uiGuard = qApp;

        m_activeTaskIds.insert(request.taskId);
        m_pending.insert(request.taskId, pending);

        QString taskId = request.taskId;

        // 4a：纯计算为短任务，submit 返回前同步完成并落库；长任务/线程见 4b。
        // （IAlgorithmService 契约允许实现选择；本最小实现不在“长算法”上同步。）
        runPending(taskId);

        // 任务句柄：cancel 设置标志；重复/失效安全。
        std::weak_ptr<Pending> weak = pending;
        auto cancelFn = [this, taskId, weak]() {
            if (auto p = weak.lock())
                p->cancelled = true;
            // 已取消：最终发一次 Cancelled（runPending 处理）；若已完成则忽略。
        };

        return std::make_shared<AlgorithmTask>(taskId, cancelFn);
    }

    void ApplyingAlgorithmService::runPending(const QString& taskId)
    {
        auto it = m_pending.find(taskId);
        if (it == m_pending.end())
            return;

        std::shared_ptr<Pending> pending = it.value();

        auto finish = [&](AA::AlgorithmResult result) {
            if (pending->finished)
                return;
            pending->finished = true;

            // 移除 active（允许之后同 taskId 复用；重复 apply 仍由 applier 去重）。
            m_activeTaskIds.remove(taskId);
            m_pending.remove(taskId);

            // 恰好一次 onFinished；UI 线程。
            FinishedHandler onFinished = pending->onFinished;
            if (onFinished) onFinished(result);
        };

        if (pending->cancelled)
        {
            AA::AlgorithmResult cancelled;
            cancelled.taskId = taskId;
            cancelled.state = AA::AlgorithmState::Cancelled;
            finish(cancelled);
            return;
        }

        // 纯计算。
        AA::AlgorithmResult result;
        try
        {
            result = m_algorithms.value(pending->request.algorithmId)(pending->request);
        }
        catch (...)
        {
            result = AA::AlgorithmResult{};
            result.taskId = taskId;
            result.state = AA::AlgorithmState::Failed;
            result.errorCode = QStringLiteral("compute_exception");
        }
        if (result.taskId.isEmpty())
            result.taskId = taskId;

        // 取消检查：取消后不再发进度，最终发一次 Cancelled。
        if (pending->cancelled)
        {
            AA::AlgorithmResult cancelled;
            cancelled.taskId = taskId;
            cancelled.state = AA::AlgorithmState::Cancelled;
            finish(cancelled);
            return;
        }

        // 进度（已取消不再发）。
        if (pending->onProgress)
        {
            AA::AlgorithmProgress progress;
            progress.taskId = taskId;
            progress.percent = 100;
            ProgressHandler onProgress = pending->onProgress;
            if (onProgress) onProgress(progress);
        }

        // submit→纯计算→apply（4a 闭环）。落库在 UI 主线程。
        if (m_applier && result.state == AA::AlgorithmState::Succeeded)
        {
            // 同 taskId 重复 apply：不重复应用/入撤销栈。约定 Rejected（可选幂等由 applier 实现）。
            if (m_appliedTaskIds.contains(taskId))
            {
                m_applier->discard(result);   // 不触碰文档
                finish(result);
                return;
            }

            AA::ApplyContext context = m_applyContext;
            if (context.sourceCommandId.isEmpty())
                context.sourceCommandId = pending->request.algorithmId;
            if (context.documentId.isEmpty())
                context.documentId = pending->request.documentId;
            if (context.workbenchId.isEmpty())
                context.workbenchId = pending->request.workbenchId;
            // expectedRevision：透传；并做真 Stale 校验（不匹配→Stale，不应用）。
            context.expectedRevision = pending->request.documentRevision;

            AA::ApplyOutcome outcome;
            if (m_revisionSource)
            {
                const quint64 current = m_revisionSource->currentRevision(context.documentId);
                const bool revisionKnown = current != ~quint64(0);
                // 文档不存在 或 文档已变 → Stale；不调用 applier.apply、不改文档。
                if (!revisionKnown || current != context.expectedRevision)
                {
                    outcome.status = AA::ApplyStatus::Stale;
                    outcome.errorCode = QStringLiteral("stale");
                    outcome.errorMessage = QStringLiteral("document revision changed");
                    // 不调用 applier.apply、不改文档；下面统一 discard 一次。
                }
                else
                {
                    outcome = m_applier->apply(result, context);   // apply 必须在 UI/主线程
                }
            }
            else
            {
                // 无 revision 来源：透传，applier 可自行校验（向后兼容 4a/4b/4c）。
                outcome = m_applier->apply(result, context);
            }

            // 不吞 outcome：Stale/Rejected/Failed 不算 applied，不记 appliedTaskIds；失败 discard。
            if (outcome.status == AA::ApplyStatus::Applied)
                m_appliedTaskIds.insert(taskId);
            else
                m_applier->discard(result);   // Stale/Rejected/Failed：不修改文档；不重复触碰
        }
        else if (m_applier && result.state != AA::AlgorithmState::Succeeded)
        {
            m_applier->discard(result);   // 失败/取消：清理临时产物，不修改文档
        }

        finish(result);
    }
}  // namespace Apr
