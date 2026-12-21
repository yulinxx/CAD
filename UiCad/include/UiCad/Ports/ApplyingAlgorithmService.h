#pragma once

// 完整异步 IAlgorithmService 实现（4f）。
//
// 固定调用链：
//   UI 命令 → submit（仅校验/暂存）
//           → QThreadPool 线程池跑纯计算 Compute（不碰 UI/场景/撤销）
//           → QMetaObject::invokeMethod(..., Qt::QueuedConnection) 回到 service 所在线程
//           → UI 线程：进度 → IResultApplier::apply → onFinished 恰好一次。
//
// 边界：
//   * algorithmId 稳定注册键；UI 不 include 具体算法头。
//   * 不传裸指针/场景对象；输入稳定 id + 值类型；纯计算 Compute 不碰 UI/场景/撤销栈。
//   * 同一 taskId 同一时刻不得重复；同一 taskId 重复 apply 由 IResultApplier 约定 Rejected。
//   * 回调在 UI/service 线程投递；QPointer 守卫；UI 对象已销毁丢弃回调。
//   * cancel 安全/重复安全；取消后不再发进度；最终发一次 Cancelled（onFinished 恰好一次）。
//   * cancel 不等待线程结束；Compute 无法被强杀，但取消后的结果不会落库。
//   * 失败/取消/Stale/Rejected/Failed 均由 IResultApplier 处理，不吞 ApplyOutcome。
// 落库原子性已在 4e 收口：2D 适配器用 DocumentTransaction 暂存后整体提交，
// 3D 删除先整批校验再执行；失败不落库，成功只压一条撤销记录。
// 仍未完成（4g）：2D 纯值几何与 applier 自建实体；与 UI::IAlgorithmTaskHandler 合并。

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>

#include <atomic>
#include <functional>
#include <memory>

#include "UiShell/Contract/AlgorithmTypes.h"
#include "UiShell/Contract/IResultApplier.h"
#include "UiShell/Contract/IDocumentRevisionSource.h"
#include "UiShell/Contract/IAlgorithmService.h"
#include "UiShell/Export.h"

namespace CadPorts
{
    // 客户需要直接构造/注册算法（命令层与测试），因此类级导出；
    // 接口本身仍由 UiShell 的纯虚契约定义。
    class UI_CUSTOMER_API ApplyingAlgorithmService : public QObject, public AA::IAlgorithmService
    {
        Q_OBJECT

    public:
        struct ComputeContext
        {
            std::function<bool()> cancelRequested;
            std::function<void(int percent, const QString& stage)> reportProgress;
        };

        // 纯计算：输入 AlgorithmRequest（值），输出 AlgorithmResult（值，可序列化 payload）。不碰 UI/场景/撤销。
        using Compute = std::function<AA::AlgorithmResult(const AA::AlgorithmRequest&)>;
        using ContextCompute = std::function<AA::AlgorithmResult(const AA::AlgorithmRequest&, const ComputeContext&)>;

        explicit ApplyingAlgorithmService(AA::IResultApplier* applier = nullptr, QObject* parent = nullptr);
        ~ApplyingAlgorithmService() override;

        // 注册纯计算算法。algorithmId 稳定；compute 不得持有/改场景。
        void registerAlgorithm(const QString& algorithmId, Compute compute);
        void registerAlgorithm(const QString& algorithmId, ContextCompute compute);

        // 设置落库端口（应用/组合层）。可空表示只回调不落库。applier 必须在 UI/service 线程使用且生命周期覆盖任务。
        void setResultApplier(AA::IResultApplier* applier) { m_applier = applier; }
        void setResultApplier(const QString& algorithmId, AA::IResultApplier* applier)
        {
            if (!algorithmId.isEmpty())
                m_algorithmAppliers.insert(algorithmId, applier);
        }

        // 落库上下文来源。
        void setApplyContext(AA::ApplyContext context) { m_applyContext = std::move(context); }

        // 文档修订号来源（应用层）。设置后 expectedRevision 与当前 revision 比对，不匹配→Stale 且不应用。
        void setDocumentRevisionSource(AA::IDocumentRevisionSource* source) { m_revisionSource = source; }
        void setDocumentRevisionSource(const QString& algorithmId, AA::IDocumentRevisionSource* source)
        {
            if (!algorithmId.isEmpty())
                m_algorithmRevisionSources.insert(algorithmId, source);
        }

        // 批 0（4g）：applier 与修订号按 documentId 解析到目标文档（多文档落库不串文档）。
        // 优先级：按 algorithmId 注册 > 按 documentId 解析 > 全局设置。
        using DocumentApplierResolver = std::function<AA::IResultApplier*(const QString& documentId)>;
        using DocumentRevisionResolver = std::function<quint64(const QString& documentId)>;
        void setDocumentApplierResolver(DocumentApplierResolver resolver)
        {
            m_documentApplierResolver = std::move(resolver);
        }
        void setDocumentRevisionResolver(DocumentRevisionResolver resolver)
        {
            m_documentRevisionResolver = std::move(resolver);
        }

        // UI 生命周期守卫：对象销毁后丢弃排队回调。默认守卫 QCoreApplication。
        void setCallbackGuard(QObject* guard) { m_callbackGuard = QPointer<QObject>(guard); }

        std::shared_ptr<AA::IAlgorithmTask> submit(
            const AA::AlgorithmRequest& request,
            ProgressHandler onProgress,
            FinishedHandler onFinished) override;

    private:
        struct Pending
        {
            AA::AlgorithmRequest request;
            FinishedHandler onFinished;
            ProgressHandler onProgress;
            std::atomic_bool cancelled{ false };
            std::atomic_bool finished{ false };
            QPointer<QObject> uiGuard;
        };

        void scheduleRejected(FinishedHandler onFinished, QPointer<QObject> uiGuard, AA::AlgorithmResult result);
        void scheduleProgress(const std::shared_ptr<Pending>& pending, const AA::AlgorithmProgress& progress);
        void scheduleApply(const std::shared_ptr<Pending>& pending, AA::AlgorithmResult result);
        void scheduleCancelled(const std::shared_ptr<Pending>& pending);
        void applyPending(const std::shared_ptr<Pending>& pending, AA::AlgorithmResult result);
        void finishOnce(const std::shared_ptr<Pending>& pending, AA::AlgorithmResult result);
        QPointer<QObject> currentUiGuard() const;

        AA::IResultApplier* m_applier = nullptr;
        QHash<QString, AA::IResultApplier*> m_algorithmAppliers;
        QHash<QString, AA::IDocumentRevisionSource*> m_algorithmRevisionSources;
        DocumentApplierResolver m_documentApplierResolver;
        DocumentRevisionResolver m_documentRevisionResolver;
        QHash<QString, ContextCompute> m_algorithms;
        QHash<QString, std::shared_ptr<Pending>> m_pending;   // 按 taskId；已完成/取消移除
        QSet<QString> m_activeTaskIds;                         // 同一时刻不得重复
        QSet<QString> m_appliedTaskIds;                        // 已成功 apply 的 taskId；重复→Rejected，不重复入撤销栈
        AA::ApplyContext m_applyContext;
        AA::IDocumentRevisionSource* m_revisionSource = nullptr;
        QPointer<QObject> m_callbackGuard;
    };
}  // namespace CadPorts

