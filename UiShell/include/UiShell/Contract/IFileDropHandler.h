#pragma once

// M7-M10 §2.5：客户不装应用级事件过滤器兜底拖放，由 shell drop target 接管。
// 本接口是 shell 拖放路由器（DropEventRouter）与客户/共享层 drop handler 之间的契约：
// 只含 Qt GUI 类型，无 CAD 依赖；"支持哪些文件" 的知识留在 handler 一侧，shell 不判断。
//
// accept/ignore 一律由各 handler 实现内部完成（如 FileDropHandler::handleDragEnter 里
  // 的 acceptProposedAction）；路由器只取用返回值决定是否消费事件，不代替 handler 改事件状态。

class QDragEnterEvent;
class QDragLeaveEvent;
class QDragMoveEvent;
class QDropEvent;

namespace AA
{
    class IFileDropHandler
    {
    public:
        virtual ~IFileDropHandler() = default;

        // 返回 true 表示事件被 handler 消费（路由器据此放行给 Qt 的过滤器结果）；
        // DragEnter/Move/Drop 返回 false 时事件继续正常派发。
        virtual bool handleDragEnter(QDragEnterEvent* event) = 0;
        virtual bool handleDragMove(QDragMoveEvent* event) = 0;
        virtual void handleDragLeave(QDragLeaveEvent* event) = 0;
        virtual bool handleDrop(QDropEvent* event) = 0;
    };
}  // namespace AA
