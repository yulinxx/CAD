#pragma once

// 算法能力的最小公共契约。
//
// 这个头文件只依赖 QtCore 值类型和标准回调，不依赖 QtWidgets、场景对象、
// 撤销管理器或任何具体客户。Shell/客户 UI 只通过它提交任务；算法实现和
// 结果落库由客户组合根注入。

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

        // 合作式取消：不要求调用方等待工作线程结束，重复调用必须安全。
        virtual void cancel() = 0;
    };

    class IAlgorithmService
    {
    public:
        using ProgressHandler = std::function<void(const AlgorithmProgress&)>;
        using FinishedHandler = std::function<void(AlgorithmResult)>;

        virtual ~IAlgorithmService() = default;

        // 只接受值类型请求；长耗时计算不得在调用线程同步执行。
        virtual std::shared_ptr<IAlgorithmTask> submit(
            const AlgorithmRequest& request,
            ProgressHandler onProgress,
            FinishedHandler onFinished) = 0;
    };
}  // namespace AA
