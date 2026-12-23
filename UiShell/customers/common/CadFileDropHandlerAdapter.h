#pragma once

#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>

#include "UiCad/Client/FileDropHandler.h"
#include "UiShell/Contract/IFileDropHandler.h"

namespace UiShellCommon
{
    // 薄胶水：把外壳 AA::IFileDropHandler 转发到共享 CadUi::FileDropHandler。
    // April/AprilX 共用，避免重复适配器实现漂移。
    class CadFileDropHandlerAdapter final : public AA::IFileDropHandler
    {
    public:
        explicit CadFileDropHandlerAdapter(CadUi::FileDropHandler& handler) : m_handler(handler) {}

        bool handleDragEnter(QDragEnterEvent* event) override { return m_handler.handleDragEnter(event); }
        bool handleDragMove(QDragMoveEvent* event) override { return m_handler.handleDragMove(event); }
        void handleDragLeave(QDragLeaveEvent* event) override { m_handler.handleDragLeave(event); }
        bool handleDrop(QDropEvent* event) override { return m_handler.handleDrop(event); }

    private:
        CadUi::FileDropHandler& m_handler;
    };
}  // namespace UiShellCommon
