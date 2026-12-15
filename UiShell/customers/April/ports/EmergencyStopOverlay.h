#pragma once

// UiShell 原生急停浮层（原 UiCad/src/UI/Widgets/EmergencyStopOverlay 迁入）。
// 纯 Qt + EmergencyStopController；不依赖 Main 旧控件目录、不依赖日志宏。
// 安全策略不变：硬回路负责安全；本浮层只请求 + 展示，不作为唯一安全防线。

#include <functional>

#include <QWidget>

#include "UiShell/Export.h"

class QLabel;
class QPushButton;
class EmergencyStopController;

namespace Apr
{
    // 客户 DLL 必须导出该类（EmergencyStopShell + UiTstEmergencyStopShell 均跨模块引用）。
    class UI_CUSTOMER_API EmergencyStopOverlay : public QWidget
    {
        Q_OBJECT

    public:
        EmergencyStopOverlay(EmergencyStopController* controller, std::function<void()> emergencyRequest,
            std::function<void()> startRequest, QWidget* parent = nullptr);

        void attachToWindow(QWidget* window);

        QPushButton* emergencyButton() const;
        QPushButton* confirmResetButton() const;
        QPushButton* startLaserButton() const;
        QLabel* stepsLabel() const;
        QLabel* safetyNoticeLabel() const;

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        void buildUi();
        void updateUi();
        void syncVisibility();
        void reposition();

        EmergencyStopController* m_controller{ nullptr };
        std::function<void()> m_emergencyRequest;
        std::function<void()> m_startRequest;
        QWidget* m_window{ nullptr };

        QPushButton* m_emergencyButton{ nullptr };
        QLabel* m_statusLabel{ nullptr };
        QLabel* m_stepsLabel{ nullptr };
        QLabel* m_resetStateLabel{ nullptr };
        QPushButton* m_confirmResetButton{ nullptr };
        QPushButton* m_startLaserButton{ nullptr };
        QLabel* m_safetyNoticeLabel{ nullptr };
    };
}  // namespace Apr
