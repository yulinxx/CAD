#include "DropEventRouter.h"

#include <QApplication>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>

#include "UiShell/Contract/IFileDropHandler.h"

namespace AA
{
    DropEventRouter::DropEventRouter(QObject* parent)
        : QObject(parent)
    {
        // 应用级过滤器是全应用唯一的拖放兜底入口（QOpenGLWidget 原生子窗口不向上冒泡）；
        // GUI-less 单测没有 QApplication，静默跳过，行为退化为"无 handler 透传"。
        if (QCoreApplication* app = QCoreApplication::instance())
            app->installEventFilter(this);
    }

    DropEventRouter::~DropEventRouter() = default;

    void DropEventRouter::setHandler(IFileDropHandler* handler)
    {
        m_handler = handler;
    }

    IFileDropHandler* DropEventRouter::handler() const
    {
        return m_handler;
    }

    bool DropEventRouter::eventFilter(QObject* watched, QEvent* event)
    {
        switch (event->type())
        {
        case QEvent::DragEnter:
            return m_handler && m_handler->handleDragEnter(static_cast<QDragEnterEvent*>(event));
        case QEvent::DragMove:
            return m_handler && m_handler->handleDragMove(static_cast<QDragMoveEvent*>(event));
        case QEvent::DragLeave:
            // Leave 没有消费语义：恒透传（与既有 FileDropHandler 一致）。
            if (m_handler)
                m_handler->handleDragLeave(static_cast<QDragLeaveEvent*>(event));
            return false;
        case QEvent::Drop:
            return m_handler && m_handler->handleDrop(static_cast<QDropEvent*>(event));
        default:
            break;
        }
        Q_UNUSED(watched);
        return false;
    }
}  // namespace AA
