#pragma once

#include <QObject>

#include <memory>

#include "UiCad/Safety.h"

namespace AA
{
class IShellRuntime;
} // namespace AA

namespace CadUi
{
class EmergencyStopOverlay;
class Services;

// 急停浮层 → UiShell 宿主窗口的窄接线。
// CustomerModule 只持有本适配器，不直接依赖 UiShell Assembly 头；
// 状态机语义、只读判定仍由 ISafetyService 持有。
class EmergencyStopShellBinding final : public QObject
{
    Q_OBJECT

public:
    explicit EmergencyStopShellBinding(QObject* parent = nullptr);
    ~EmergencyStopShellBinding() override;

    EmergencyStopShellBinding(const EmergencyStopShellBinding&) = delete;
    EmergencyStopShellBinding& operator=(const EmergencyStopShellBinding&) = delete;

    void attach(AA::IShellRuntime* runtime, Services& services);
    void detach();

    EmergencyStopOverlay* overlay() const;

private:
    bool attachToHost();
    void attachWhenHostReady();

    std::unique_ptr<EmergencyStopOverlay> m_overlay;
    std::unique_ptr<ISafetySubscription> m_stateSub;
    AA::IShellRuntime* m_runtime = nullptr;
    ISafetyService* m_safety = nullptr;
    bool m_attached = false;
};
} // namespace CadUi
