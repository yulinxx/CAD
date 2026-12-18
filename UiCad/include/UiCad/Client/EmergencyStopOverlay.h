#pragma once

// 急停浮层（UiCad 标准客户端实现）：纯 Qt + ISafetyService；
// 不依赖具体状态机/操作总线，也不依赖日志宏。
// 安全策略不变：硬回路负责安全；本浮层只请求 + 展示，不作为唯一安全防线。

#include <functional>
#include <memory>

#include <QWidget>

#include "UiCad/Safety.h"

class QLabel;
class QPushButton;

namespace CadUi
{
class EmergencyStopOverlay : public QWidget
{
    Q_OBJECT

public:
    EmergencyStopOverlay(ISafetyService& safety, std::function<void()> startRequest, QWidget* parent = nullptr);
    ~EmergencyStopOverlay() override;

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

    ISafetyService* m_safety{ nullptr };
    std::unique_ptr<ISafetySubscription> m_stateSub;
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
} // namespace CadUi
