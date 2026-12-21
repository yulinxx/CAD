#pragma once

#include <functional>
#include <memory>

namespace CadUi
{
class IEditHistorySubscription
{
public:
    virtual ~IEditHistorySubscription() = default;
};

// 撤销/重做窄接口：状态、操作与状态变化订阅。
class IEditHistory
{
public:
    virtual ~IEditHistory() = default;

    virtual bool canUndo() const = 0;
    virtual bool canRedo() const = 0;
    virtual void undo() = 0;
    virtual void redo() = 0;

    // 编辑状态变化：撤销栈变化（原 OperationBus::undoStateChanged），
    // 或一次操作成功完成（原 OperationBus::operationCompleted(success == true)）。
    // 2D 与 3D（BUILD_UI3D）总线并入同一订阅；同一轮事件循环可能连发多次，
    // 合并由订阅方负责（CommandStateBridge 用 0ms 单发定时器）。
    // handler 为空返回 nullptr；返回句柄析构即退订。
    virtual std::unique_ptr<IEditHistorySubscription> subscribeChanged(std::function<void()> handler) = 0;
};
}
