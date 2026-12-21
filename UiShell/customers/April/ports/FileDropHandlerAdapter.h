#pragma once

#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>

#include "UiShell/Contract/IFileDropHandler.h"

namespace CadUi
{
    class FileDropHandler;
}

namespace Apr
{
    // 客户侧薄胶水：把外壳的 AA::IFileDropHandler 契约转发到共享的 CadUi::FileDropHandler。
    // 与 CommandStateBridgeRuntime 同款：让 CustomerModule.cpp 不直接 include 共享层实现头。
    class FileDropHandlerAdapter final : public AA::IFileDropHandler
    {
    public:
        explicit FileDropHandlerAdapter(CadUi::FileDropHandler& handler);

        bool handleDragEnter(QDragEnterEvent* event) override;
        bool handleDragMove(QDragMoveEvent* event) override;
        void handleDragLeave(QDragLeaveEvent* event) override;
        bool handleDrop(QDropEvent* event) override;

    private:
        CadUi::FileDropHandler& m_handler;
    };
}  // namespace Apr
