#include "UiCad/Ports/ApplyingAlgorithmService.h"

#include <QCoreApplication>
#include <QMetaObject>
#include <QPointer>
#include <QThreadPool>

#include <utility>

namespace CadPorts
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

        AA::AlgorithmResult cancelledResult(const QString& taskId)
        {
            AA::AlgorithmResult r;
            r.taskId = taskId;
            r.state = AA::AlgorithmState::Cancelled;
            r.errorCode = QStringLiteral("cancelled");
            return r;
        }
    }

    ApplyingAlgorithmService::ApplyingAlgorithmService(AA::IResultApplier* applier, QObject* parent)
        : QObject(parent)
        , m_applier(applier)
    {
    }

    ApplyingAlgorithmService::~ApplyingAlgorithmService()
    {
        // 不再向外回调；Qt 会移除发往本对象的 queued event。
        for (const auto& pending : m_pending)
        {
            pending->cancelled.store(true, std::memory_order_release);
            pending->finished.store(true, std::memory_order_release);
        }
        m_pending.clear();
        m_activeTaskIds.clear();
    }

    void ApplyingAlgorithmService::registerAlgorithm(const QString& algorithmId, Compute compute)
    {
        if (algorithmId.isEmpty() || !compute)
            return;
        registerAlgorithm(algorithmId, [compute = std::move(compute)](
            const AA::AlgorithmRequest& request, const ComputeContext&) {
            return compute(request);
        });
    }

    void ApplyingAlgorithmService::registerAlgorithm(const QString& algorithmId, ContextCompute compute)
    {
        if (algorithmId.isEmpty())
            return;
        m_algorithms.insert(algorithmId, std::move(compute));
    }

    QPointer<QObject> ApplyingAlgorithmService::currentUiGuard() const
    {
        if (m_callbackGuard)
            return m_callbackGuard;
        return QPointer<QObject>(QCoreApplication::instance());
    }

    void ApplyingAlgorithmService::scheduleRejected(FinishedHandler onFinished,
        QPointer<QObject> uiGuard,
        AA::AlgorithmResult result)
    {
        QPointer<ApplyingAlgorithmService> serviceGuard(this);
        QMetaObject::invokeMethod(QCoreApplication::instance(),
            [serviceGuard, uiGuard, onFinished = std::move(onFinished), result = std::move(result)]() mutable {
                if (!serviceGuard)
                    return;
                if (!uiGuard)
                    return;
                if (onFinished)
                    onFinished(std::move(result));
            },
            Qt::QueuedConnection);
    }

    void ApplyingAlgorithmService::scheduleProgress(const std::shared_ptr<Pending>& pending,
        const AA::AlgorithmProgress& progress)
    {
        if (!pending || pending->cancelled.load(std::memory_order_acquire))
            return;
        if (pending->finished.load(std::memory_order_acquire))
            return;

        QPointer<ApplyingAlgorithmService> serviceGuard(this);
        QMetaObject::invokeMethod(QCoreApplication::instance(),
            [serviceGuard, pending, progress]() {
                if (!serviceGuard)
                    return;
                // 取消后不再发进度；已结束任务也不再发进度。
                if (pending->cancelled.load(std::memory_order_acquire))
                    return;
                if (pending->finished.load(std::memory_order_acquire))
                    return;
                if (!pending->uiGuard)
                    return;

                ProgressHandler onProgress = pending->onProgress;
                if (onProgress)
                    onProgress(progress);
            },
            Qt::QueuedConnection);
    }

    void ApplyingAlgorithmService::scheduleApply(const std::shared_ptr<Pending>& pending, AA::AlgorithmResult result)
    {
        if (!pending)
            return;

        QPointer<ApplyingAlgorithmService> serviceGuard(this);
        QMetaObject::invokeMethod(QCoreApplication::instance(),
            [serviceGuard, pending, result = std::move(result)]() mutable {
                if (!serviceGuard)
                    return;
                serviceGuard->applyPending(pending, std::move(result));
            },
            Qt::QueuedConnection);
    }

    void ApplyingAlgorithmService::scheduleCancelled(const std::shared_ptr<Pending>& pending)
    {
        if (!pending)
            return;

        QPointer<ApplyingAlgorithmService> serviceGuard(this);
        QMetaObject::invokeMethod(QCoreApplication::instance(),
            [serviceGuard, pending]() {
                if (!serviceGuard)
                    return;
                serviceGuard->finishOnce(pending, cancelledResult(pending->request.taskId));
            },
            Qt::QueuedConnection);
    }

    std::shared_ptr<AA::IAlgorithmTask> ApplyingAlgorithmService::submit(
        const AA::AlgorithmRequest& request,
        ProgressHandler onProgress,
        FinishedHandler onFinished)
    {
        QString taskId = request.taskId;

        auto makeNoopTask = [taskId]() {
            return std::make_shared<AlgorithmTask>(taskId, []() {});
        };

        // 参数校验（只校验；不在调用线程跑长算法）。拒绝也在 UI 线程 queued 回调。
        auto reject = [&](QString errorCode, QString errorMessage) -> std::shared_ptr<AA::IAlgorithmTask> {
            AA::AlgorithmResult result;
            result.taskId = taskId;
            result.state = AA::AlgorithmState::Failed;
            result.errorCode = std::move(errorCode);
            result.errorMessage = std::move(errorMessage);
            scheduleRejected(std::move(onFinished), currentUiGuard(), std::move(result));
            return makeNoopTask();
        };

        if (taskId.isEmpty())
            return reject(QStringLiteral("empty_task_id"), QString());

        if (request.algorithmId.isEmpty() || !m_algorithms.contains(request.algorithmId))
            return reject(QStringLiteral("unknown_algorithm"), QStringLiteral("algorithmId not registered"));

        // 同一 taskId 同一时刻不得重复。
        if (m_activeTaskIds.contains(taskId) || m_pending.contains(taskId))
            return reject(QStringLiteral("duplicate_task_id"), QString());

        ContextCompute compute = m_algorithms.value(request.algorithmId);
        if (!compute)
            return reject(QStringLiteral("unknown_algorithm"), QStringLiteral("algorithmId not registered"));

        auto pending = std::make_shared<Pending>();
        pending->request = request;
        pending->onFinished = std::move(onFinished);
        pending->onProgress = std::move(onProgress);
        pending->uiGuard = currentUiGuard();

        m_activeTaskIds.insert(taskId);
        m_pending.insert(taskId, pending);

        // 任务句柄：cancel 设置原子标志；重复/失效安全；不等待线程结束。
        std::weak_ptr<Pending> weak = pending;
        auto cancelFn = [weak]() {
            if (auto p = weak.lock())
            {
                // 已结束/已取消则忽略；不额外发 Cancelled（onFinished 恰好一次由 finishOnce 保证）。
                if (!p->finished.load(std::memory_order_acquire))
                    p->cancelled.store(true, std::memory_order_release);
            }
        };

        QPointer<ApplyingAlgorithmService> serviceGuard(this);
        AA::AlgorithmRequest requestCopy = request;

        // 4f：纯计算在线程池；worker 不持有 service 指针，只捕获 weak_ptr 与值。
        QThreadPool::globalInstance()->start(
            [serviceGuard, pending, requestCopy = std::move(requestCopy), compute = std::move(compute)]() mutable {
                if (!serviceGuard)
                    return;

                auto scheduleCancelledIfCancelled = [&]() -> bool {
                    if (pending->cancelled.load(std::memory_order_acquire))
                    {
                        if (serviceGuard)
                            serviceGuard->scheduleCancelled(pending);
                        return true;
                    }
                    return false;
                };

                if (scheduleCancelledIfCancelled())
                    return;

                ComputeContext computeContext;
                computeContext.cancelRequested = [pending]() {
                    return pending->cancelled.load(std::memory_order_acquire);
                };
                computeContext.reportProgress = [serviceGuard, pending, requestCopy](int percent, const QString& stage) {
                    if (!serviceGuard || pending->finished.load(std::memory_order_acquire))
                        return;
                    AA::AlgorithmProgress progress;
                    progress.taskId = requestCopy.taskId;
                    progress.percent = qBound(0, percent, 99);
                    progress.stage = stage;
                    serviceGuard->scheduleProgress(pending, progress);
                };

                AA::AlgorithmResult result;
                try
                {
                    result = compute(requestCopy, computeContext);
                }
                catch (...)
                {
                    result = AA::AlgorithmResult{};
                    result.taskId = requestCopy.taskId;
                    result.state = AA::AlgorithmState::Failed;
                    result.errorCode = QStringLiteral("compute_exception");
                    result.errorMessage = QStringLiteral("pure compute threw");
                }

                if (result.taskId.isEmpty())
                    result.taskId = requestCopy.taskId;

                // 取消检查：取消后不再发进度，最终发一次 Cancelled。
                if (scheduleCancelledIfCancelled())
                    return;

                // 非 Succeeded 不落库；由 applyPending 统一 discard + finish。
                // Succeeded 先发进度，再排队落库；queued 顺序保证 progress → apply → finished。
                if (result.state == AA::AlgorithmState::Succeeded && !pending->cancelled.load(std::memory_order_acquire))
                {
                    AA::AlgorithmProgress progress;
                    progress.taskId = requestCopy.taskId;
                    progress.percent = 100;
                    if (serviceGuard)
                        serviceGuard->scheduleProgress(pending, progress);
                }

                if (scheduleCancelledIfCancelled())
                    return;

                if (serviceGuard)
                    serviceGuard->scheduleApply(pending, std::move(result));
            });

        return std::make_shared<AlgorithmTask>(taskId, std::move(cancelFn));
    }

    void ApplyingAlgorithmService::applyPending(const std::shared_ptr<Pending>& pending, AA::AlgorithmResult result)
    {
        if (!pending)
            return;

        const QString taskId = pending->request.taskId;
        // 解析优先级：按 algorithmId 注册 > 按 documentId 解析 > 全局设置。
        AA::IResultApplier* applier = m_algorithmAppliers.value(pending->request.algorithmId, nullptr);
        if (!applier && m_documentApplierResolver)
            applier = m_documentApplierResolver(pending->request.documentId);
        if (!applier)
            applier = m_applier;

        // 取消后不再落库；最终发一次 Cancelled。
        if (pending->cancelled.load(std::memory_order_acquire))
        {
            if (applier)
                applier->discard(result);   // 不触碰文档；清理临时产物
            finishOnce(pending, cancelledResult(taskId));
            return;
        }

        // 非 Succeeded：清理临时产物，不修改文档；不发 Succeeded 进度。
        if (result.state != AA::AlgorithmState::Succeeded)
        {
            if (applier)
                applier->discard(result);
            finishOnce(pending, std::move(result));
            return;
        }

        // 同 taskId 已成功落库：拒绝再次应用，且最终结果不得伪装成 Applied。
        if (m_appliedTaskIds.contains(taskId))
        {
            result.state = AA::AlgorithmState::Failed;
            result.errorCode = QStringLiteral("duplicate_task_id");
            result.errorMessage = QStringLiteral("task result was already applied");
            if (applier)
                applier->discard(result);   // 不再次落库，只清理本次计算产物
            finishOnce(pending, std::move(result));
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
        AA::IDocumentRevisionSource* revisionSource =
            m_algorithmRevisionSources.value(pending->request.algorithmId, m_revisionSource);
        // 修订号来源：按算法注册的 source 优先，其次按 documentId 解析。
        bool revisionChecked = revisionSource != nullptr;
        quint64 currentRevision = 0;
        if (revisionSource)
        {
            currentRevision = revisionSource->currentRevision(context.documentId);
        }
        else if (m_documentRevisionResolver)
        {
            revisionChecked = true;
            currentRevision = m_documentRevisionResolver(context.documentId);
        }

        if (!applier)
        {
            // 可空 applier：只回调，不落库。仍视为 Succeeded，但不记 appliedTaskIds。
        }
        else if (revisionChecked)
        {
            const bool revisionKnown = currentRevision != ~quint64(0);
            // 文档不存在 或 文档已变 → Stale；不调用 applier.apply、不改文档；下面统一 discard 一次。
            if (!revisionKnown || currentRevision != context.expectedRevision)
            {
                outcome.status = AA::ApplyStatus::Stale;
                outcome.errorCode = QStringLiteral("stale");
                outcome.errorMessage = QStringLiteral("document revision changed");
            }
            else
            {
                outcome = applier->apply(result, context);   // apply 必须在 UI/service 线程
            }
        }
        else
        {
            // 无 revision 来源：透传，applier 可自行校验（向后兼容 4a/4b/4c/4d/4e）。
            outcome = applier->apply(result, context);
        }

        // 不吞 outcome：Stale/Rejected/Failed 不算 applied，不记 appliedTaskIds；失败 discard。
        if (applier)
        {
            if (outcome.status == AA::ApplyStatus::Applied)
            {
                m_appliedTaskIds.insert(taskId);
            }
            else
            {
                // 计算成功不代表落库成功：最终回调必须携带真实的 Stale/Rejected/Failed。
                result.state = AA::AlgorithmState::Failed;
                if (!outcome.errorCode.isEmpty())
                    result.errorCode = outcome.errorCode;
                else if (outcome.status == AA::ApplyStatus::Stale)
                    result.errorCode = QStringLiteral("stale");
                else if (outcome.status == AA::ApplyStatus::Rejected)
                    result.errorCode = QStringLiteral("apply_rejected");
                else
                    result.errorCode = QStringLiteral("apply_failed");
                if (!outcome.errorMessage.isEmpty())
                    result.errorMessage = outcome.errorMessage;
                applier->discard(result);   // Stale/Rejected/Failed：不修改文档；不重复触碰
            }
        }

        finishOnce(pending, std::move(result));
    }

    void ApplyingAlgorithmService::finishOnce(const std::shared_ptr<Pending>& pending, AA::AlgorithmResult result)
    {
        if (!pending)
            return;

        bool expected = false;
        if (!pending->finished.compare_exchange_strong(expected, true, std::memory_order_acq_rel))
            return;

        const QString taskId = pending->request.taskId;
        m_activeTaskIds.remove(taskId);
        m_pending.remove(taskId);

        // 取消后不再发进度：finished 已置 true，已排队的 progress 会被 scheduleProgress 过滤；
        // 本函数只发送一次 onFinished。
        if (!pending->uiGuard)
            return;

        FinishedHandler onFinished = std::move(pending->onFinished);
        if (onFinished)
            onFinished(std::move(result));
    }
}  // namespace CadPorts
