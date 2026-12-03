#pragma once

// 算法服务端口（原设计草案落成真正接口；客户/UiShell 共用，置于客户端口层避免 UiShell 核心公开头携带标准库类型）。
//
// 固定调用链：
//   UI 命令 → IAlgorithmService::submit(AlgorithmRequest)
//           → 算法层（纯计算，不碰 UI/场景/撤销栈）
//           → AlgorithmProgress / AlgorithmResult
//           → IResultApplier::apply(result, context)（应用层落库 + 入栈 + 通知）
//           → UI 通过现有端口刷新
//
// 边界：
//   * 只用 QtCore 值类型；禁止 QtWidgets/QtGui/QObject 信号。
//   * 不传裸指针/场景对象；输入用稳定 id + 值类型参数，输出 payload 可序列化。
//   * 算法层禁止持有 IShellRuntime / SceneDocument / SceneManager / UndoRedoManager /
//     SceneEditService / LayerManager / 面板/工具栏/视口指针。
//   * submit 不在调用线程同步跑长算法；不允许同一 taskId 同时重复。
//   * 回调在 UI 线程投递；UI 对象已销毁时服务侧丢弃回调（弱引用/生命周期令牌）。
//   * onFinished 恰好调用一次；取消后允许不再发进度，但最终发一次 Cancelled。

#include <functional>
#include <memory>

#include "UiShell/Contract/AlgorithmTypes.h"

namespace AA
{
    class IAlgorithmTask
    {
    public:
        virtual ~IAlgorithmTask() = default;
        virtual AlgorithmTaskId id() const = 0;
        virtual void cancel() = 0;      // 不等待线程结束；重复取消/句柄失效安全
    };

    class IAlgorithmService
    {
    public:
        using ProgressHandler = std::function<void(const AlgorithmProgress&)>;
        using FinishedHandler = std::function<void(AlgorithmResult)>;

        virtual ~IAlgorithmService() = default;

        // 返回任务句柄；submit 只做参数校验、排队和线程调度，不同步跑长算法。
        virtual std::shared_ptr<IAlgorithmTask> submit(
            const AlgorithmRequest& request,
            ProgressHandler onProgress,
            FinishedHandler onFinished) = 0;
    };
}  // namespace AA
