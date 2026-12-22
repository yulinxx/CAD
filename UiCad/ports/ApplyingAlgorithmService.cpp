#include "UiCad/Ports/ApplyingAlgorithmService.h"

#include <QCoreApplication>
#include <QMetaObject>
#include <QPointer>
#include <QThread>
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

        /// 算法专用线程池：与 QThreadPool::globalInstance() 隔离，避免长算法占满
        /// 全局池拖慢 UI/IO 侧的后台任务；线程数预留至少 1 核给主线程。
        class AlgorithmThreadPool final : public QThreadPool
        {
        public:
            AlgorithmThreadPool()
            {
                setMaxThreadCount(qMax(2, QThread::idealThreadCount() - 1));
                setExpiryTimeout(30000);
            }
        };
    }

    ApplyingAlgorithmService::ApplyingAlgorithmService(AA::IResultApplier* applier, QObject* parent)
        : QObject(parent)
        , m_applier(applier)
        , m_lifetime(std::make_shared<ServiceLifetime>())
    {
        m_lifetime->service = this;
    }

    ApplyingAlgorithmService::~ApplyingAlgorithmService()
    {
        // 先摘掉 service 指针：worker 线程随后只经 lifetime 互斥锁访问，拿到空即丢弃投递。
        {
            std::lock_guard<std::mutex> lock(m_lifetime->mutex);
            m_lifetime->service = nullptr;
        }
        // 不再向外回调；Qt 会移除发往本对象的 queued event。
        for (const auto& pending : m_pending)
        {
            pending->cancelled.store(true, std::memory_order_release);
            pending->finished.store(true, std::memory_order_release);
        }
        m_pending.clear();
        m_activeTaskIds.clear();
    }

    QThreadPool& ApplyingAlgorithmService::algorithmPool()
    {
        static AlgorithmThreadPool pool;
        return pool;
    }

    void ApplyingAlgorithmService::postToMain(const std::shared_ptr<ServiceLifetime>& lifetime,
        std::function<void(ApplyingAlgorithmService&)> fn)
    {
        QCoreApplication* app = QCoreApplication::instance();
        if (!app || !lifetime || !fn)
            return;

        QMetaObject::invokeMethod(app,
            [lifetime, fn = std::move(fn)]() mutable {
                ApplyingAlgorithmService* service = nullptr;
                {
                    std::lock_guard<std::mutex> lock(lifetime->mutex);
                    service = lifetime->service;
                }
                if (service)
                    fn(*service);
            },
            Qt::QueuedConnection);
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

    AA::IResultApplier* ApplyingAlgorithmService::resolveApplier(const AA::AlgorithmRequest& request) const
    {
        AA::IResultApplier* applier = m_algorithmAppliers.value(request.algorithmId, nullptr);
        if (!applier && m_documentApplierResolver)
            applier = m_documentApplierResolver(request.documentId, request.algorithmId);
        if (!applier)
            applier = m_applier;
        return applier;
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

    void ApplyingAlgorithmService::drainProgress(const std::shared_ptr<Pending>& pending)
    {
        if (!pending)
            return;

        // 先复位标志再取最新值：worker 若在之后写入，会看到 false 并再投递一次 drain，
        // 不会漏掉最后一次进度；期间被覆盖的中间值按 latest-wins 丢弃。
        pending->progressScheduled.store(false, std::memory_order_release);

        if (pending->cancelled.load(std::memory_order_acquire))
            return;
        if (pending->finished.load(std::memory_order_acquire))
            return;
        if (!pending->uiGuard)
            return;

        int percent = -1;
        QString stage;
        {
            std::lock_guard<std::mutex> lock(pending->progressMutex);
            percent = pending->latestPercent;
            stage = pending->latestStage;
            pending->latestPercent = -1;
            pending->latestStage.clear();
        }
        if (percent < 0)
            return;

        AA::AlgorithmProgress progress;
        progress.taskId = pending->request.taskId;
        progress.percent = percent;
        progress.stage = stage;

        ProgressHandler onProgress = pending->onProgress;
        if (onProgress)
            onProgress(progress);
    }

    void ApplyingAlgorithmService::finishCancelled(const std::shared_ptr<Pending>& pending)
    {
        if (!pending)
            return;
        if (pending->finished.load(std::memory_order_acquire))
            return;
        finishOnce(pending, cancelledResult(pending->request.taskId));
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

        // 文档忙标记：任务期间计入文档生命周期，关闭文档时延迟释放直到任务收尾。
        // 文档已进入 closing 时拒绝新任务（不得把已关闭场景重新建回来）。
        if (!request.documentId.isEmpty() && m_beginDocumentTask
            && !m_beginDocumentTask(request.documentId))
        {
            return reject(QStringLiteral("document_closing"),
                QStringLiteral("document is closing or unavailable"));
        }

        auto pending = std::make_shared<Pending>();
        pending->request = request;
        pending->onFinished = std::move(onFinished);
        pending->onProgress = std::move(onProgress);
        pending->uiGuard = currentUiGuard();

        m_activeTaskIds.insert(taskId);
        m_pending.insert(taskId, pending);

        // 任务句柄：cancel 设置原子标志并在主线程立即收尾（不等不可强杀的 Compute 返回）；
        // 重复/失效安全；不等待线程结束；onFinished 恰好一次由 finishOnce 保证。
        const std::shared_ptr<ServiceLifetime> lifetime = m_lifetime;
        std::weak_ptr<Pending> weak = pending;
        auto cancelFn = [weak, lifetime]() {
            auto p = weak.lock();
            if (!p)
                return;
            if (p->finished.load(std::memory_order_acquire))
                return;
            const bool firstCancel = !p->cancelled.exchange(true, std::memory_order_acq_rel);
            if (firstCancel)
            {
                postToMain(lifetime, [p](ApplyingAlgorithmService& service) {
                    service.finishCancelled(p);
                });
            }
        };

        AA::AlgorithmRequest requestCopy = request;

        // 4f：纯计算在线程池；worker 不持有 service 指针/QPointer，只捕获 lifetime 与值，
        // 所有回到 UI/service 线程的动作都经 postToMain 在主线程取 service 指针后执行。
        algorithmPool().start(
            [lifetime, pending, requestCopy = std::move(requestCopy), compute = std::move(compute)]() mutable {
                if (pending->cancelled.load(std::memory_order_acquire) ||
                    pending->finished.load(std::memory_order_acquire))
                    return;

                // 进度合并：只保留最新值，主线程一次 drain 取走，避免高频进度淹没事件队列。
                auto queueProgress = [lifetime, pending, taskId = requestCopy.taskId](
                                         int percent, const QString& stage) {
                    if (pending->finished.load(std::memory_order_acquire) ||
                        pending->cancelled.load(std::memory_order_acquire))
                        return;
                    {
                        std::lock_guard<std::mutex> lock(pending->progressMutex);
                        pending->latestPercent = percent;
                        pending->latestStage = stage;
                    }
                    if (!pending->progressScheduled.exchange(true, std::memory_order_acq_rel))
                    {
                        postToMain(lifetime, [pending](ApplyingAlgorithmService& service) {
                            service.drainProgress(pending);
                        });
                    }
                };

                ComputeContext computeContext;
                computeContext.cancelRequested = [pending]() {
                    return pending->cancelled.load(std::memory_order_acquire);
                };
                computeContext.reportProgress = [queueProgress](int percent, const QString& stage) {
                    queueProgress(qBound(0, percent, 99), stage);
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

                // 取消/已收尾：不再发进度、不落库；最终 Cancelled 已由 finishCancelled 投递。
                if (pending->cancelled.load(std::memory_order_acquire) ||
                    pending->finished.load(std::memory_order_acquire))
                    return;

                // 非 Succeeded 不落库；由 applyPending 统一 discard + finish。
                // Succeeded 先排队最终进度，再排队落库；queued 顺序保证 progress → apply → finished。
                if (result.state == AA::AlgorithmState::Succeeded)
                {
                    queueProgress(100, QString());
                }

                postToMain(lifetime, [pending, result = std::move(result)](
                                         ApplyingAlgorithmService& service) mutable {
                    service.applyPending(pending, std::move(result));
                });
            });

        return std::make_shared<AlgorithmTask>(taskId, std::move(cancelFn));
    }

    void ApplyingAlgorithmService::applyPending(const std::shared_ptr<Pending>& pending, AA::AlgorithmResult result)
    {
        if (!pending)
            return;

        const QString taskId = pending->request.taskId;
        AA::IResultApplier* applier = resolveApplier(pending->request);

        // 已由取消/其它终态收尾：不再落库，也不再重复回调（onFinished 恰好一次）。
        if (pending->finished.load(std::memory_order_acquire))
            return;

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
            currentRevision = m_documentRevisionResolver(context.documentId, context.workbenchId);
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
        // 与 begin 配对：finishOnce 由 CAS 保证恰好一次。
        if (!pending->request.documentId.isEmpty() && m_endDocumentTask)
            m_endDocumentTask(pending->request.documentId);
        if (!pending)
            return;

        bool expected = false;
        if (!pending->finished.compare_exchange_strong(expected, true, std::memory_order_acq_rel))
            return;

        const QString taskId = pending->request.taskId;
        m_activeTaskIds.remove(taskId);
        m_pending.remove(taskId);

        // 取消后不再发进度：finished 已置 true，已排队的 drain 会被过滤；
        // 本函数只发送一次 onFinished。
        if (!pending->uiGuard)
            return;

        FinishedHandler onFinished = std::move(pending->onFinished);
        if (onFinished)
            onFinished(std::move(result));
    }
}  // namespace CadPorts
