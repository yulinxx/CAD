#include "FileDropHandlerAdapter.h"

#include "UiCad/Client/FileDropHandler.h"

namespace Apr
{
    FileDropHandlerAdapter::FileDropHandlerAdapter(CadUi::FileDropHandler& handler)
        : m_handler(handler)
    {
    }

    bool FileDropHandlerAdapter::handleDragEnter(QDragEnterEvent* event)
    {
        return m_handler.handleDragEnter(event);
    }

    bool FileDropHandlerAdapter::handleDragMove(QDragMoveEvent* event)
    {
        return m_handler.handleDragMove(event);
    }

    void FileDropHandlerAdapter::handleDragLeave(QDragLeaveEvent* event)
    {
        m_handler.handleDragLeave(event);
    }

    bool FileDropHandlerAdapter::handleDrop(QDropEvent* event)
    {
        return m_handler.handleDrop(event);
    }
}  // namespace Apr
