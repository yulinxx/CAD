#pragma once

#include <QObject>

class QDragEnterEvent;
class QDragLeaveEvent;
class QDragMoveEvent;
class QDropEvent;

namespace AA
{
    class IFileDropHandler;

    // shell 拖放路由器：全应用唯一一个 QApplication 级事件过滤器的持有者。
    // 只负责把四类拖放事件转发给当前注册的 AA::IFileDropHandler 并以其返回值作为
    // 过滤器结果；不判断扩展名/mime（"支持哪些文件" 的知识留在客户侧 handler），
    // 也不修改事件状态（accept/ignore 一律由 handler 方法内部完成）。
    // 无 handler 时事件原样透达；DragLeave 恒返回 false（与既有 FileDropHandler 一致）。
    // QApplication::instance() 为空时（GUI-less 单测）静默跳过安装。
    class DropEventRouter final : public QObject
    {
        Q_OBJECT

    public:
        explicit DropEventRouter(QObject* parent = nullptr);
        ~DropEventRouter() override;

        void setHandler(IFileDropHandler* handler);
        IFileDropHandler* handler() const { return m_handler; }

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        IFileDropHandler* m_handler = nullptr;  // 不拥有；逐事件判空
    };
}  // namespace AA
