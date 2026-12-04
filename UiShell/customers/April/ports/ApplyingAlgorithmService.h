#pragma once

// 最小可用 IAlgorithmService 实现 + submit→纯计算→IResultApplier::apply 闭环（4a）。
//
// 边界（对齐 UiShell/Contract/IAlgorithmService.h 草案→真接口）：
//   * submit 只做参数校验/排队，不在调用线程同步跑长算法（这里用 QTimer 排队到事件循环）。
//   * algorithmId 稳定注册键；UI 不 include 具体算法头。
//   * 不传裸指针/场景对象；输入稳定 id + 值类型；纯计算 Compute 不碰 UI/场景/撤销栈。
//   * 同一 taskId 同时不得重复；同一 taskId 重复 apply 由 IResultApplier 约定 Rejected。
//   * 回调在 UI 线程投递；UI 对象已销毁丢弃回调（QPointer 守卫）；onFinished 恰好一次。
//   * cancel 安全/重复安全；取消后不再发进度，最终发一次 Cancelled。
//   * submit→纯计算→onFinished→（本实现）IResultApplier::apply(result, context)。
//
// 仍未完成（4f/4g）：
//   * 完整异步线程与真正的取消/线程池；
//   * 2D 纯值几何与 applier 自建实体；
//   * 与 UI::IAlgorithmTaskHandler 合并。
// 落库原子性已在 4e 收口：2D 适配器用 DocumentTransaction 暂存后整体提交，
// 3D 删除先整批校验再执行；失败不落库，成功只压一条撤销记录。

#include <QHash>
#include <QPointer>
#include <QSet>

#include <functional>
#include <memory>

#include "UiShell/Contract/AlgorithmTypes.h"
#include "UiShell/Contract/IResultApplier.h"
#include "UiShell/Contract/IDocumentRevisionSource.h"
#include "IAlgorithmService.h"   // customer 层 AA::IAlgorithmService

class QTimer;

namespace Apr
{
    class ApplyingAlgorithmService : public AA::IAlgorithmService
    {
    public:
        // 纯计算：输入 AlgorithmRequest（值），输出 AlgorithmResult（值，可序列化 payload）。不碰 UI/场景/撤销。
        using Compute = std::function<AA::AlgorithmResult(const AA::AlgorithmRequest&)>;

        explicit ApplyingAlgorithmService(AA::IResultApplier* applier = nullptr);
        ~ApplyingAlgorithmService() override;

        // 注册纯计算算法。algorithmId 稳定；compute 不得持有/改场景。
        void registerAlgorithm(const QString& algorithmId, Compute compute);

        // 设置落库端口（应用/组合层）。可空表示只回调不落库。
        void setResultApplier(AA::IResultApplier* applier) { m_applier = applier; }

        // 落库上下文来源。
        void setApplyContext(AA::ApplyContext context) { m_applyContext = std::move(context); }

        // 文档修订号来源（应用层）。设置后 expectedRevision 与当前 revision 比对，不匹配→Stale 且不应用。
        void setDocumentRevisionSource(AA::IDocumentRevisionSource* source) { m_revisionSource = source; }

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
            bool cancelled = false;
            bool finished = false;
            QPointer<QObject> uiGuard;
        };

        void runPending(const QString& taskId);

        AA::IResultApplier* m_applier = nullptr;
        QHash<QString, Compute> m_algorithms;
        QHash<QString, std::shared_ptr<Pending>> m_pending;   // 按 taskId；已完成/取消移除
        QSet<QString> m_activeTaskIds;                         // 同一时刻不得重复
        QSet<QString> m_appliedTaskIds;                        // 已成功 apply 的 taskId；重复→Rejected，不重复入撤销栈
        AA::ApplyContext m_applyContext;
        AA::IDocumentRevisionSource* m_revisionSource = nullptr;
    };
}  // namespace Apr
