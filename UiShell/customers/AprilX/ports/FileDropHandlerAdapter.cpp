#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "FileDropHandlerAdapter.h"

#include "UiCad/Client/FileDropHandler.h"

namespace AprX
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
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
