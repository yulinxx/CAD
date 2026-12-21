#include "UiCad/Client/EmergencyStopShellBinding.h"

#include "UiCad/Client/EmergencyStopOverlay.h"

#include "UiShell/Assembly/IShellRuntime.h"

#include "UI/Safety/EmergencyStopFeature.h"
#include "UiCad/CommandIds.h"
#include "UiCad/Commands.h"
#include "UiCad/Services.h"

#include <QDebug>
#include <QTimer>

namespace CadUi
{
EmergencyStopShellBinding::EmergencyStopShellBinding(QObject* parent)
    : QObject(parent)
{
}

EmergencyStopShellBinding::~EmergencyStopShellBinding()
{
    detach();
}

void EmergencyStopShellBinding::attach(AA::IShellRuntime* runtime, Services& services)
{
    detach();

    if (!EmergencyStopFeature::kEnabled)
        return;

    if (!runtime || !services.safety().isAvailable())
    {
        qCritical().noquote()
            << "[UiCad] Emergency stop overlay not created: runtime is not ready or safety service is unavailable";
        return;
    }

    m_runtime = runtime;
    m_safety = &services.safety();
    m_overlay = std::make_unique<EmergencyStopOverlay>(services.safety(),
        [&services]() {
            services.commandExecutor().execute2D(QStringLiteral("laser.start_process"), {});
        });

    // bindRuntime() 早于 attachWindow()：宿主窗口可能还不存在，等一轮事件循环再挂。
    if (!attachToHost())
    {
        QTimer::singleShot(0, this, [this]() { attachWhenHostReady(); });
        return;
    }

    m_stateSub = m_safety->subscribeChanged([this]() {
        if (m_runtime && m_safety)
            m_runtime->setSafetyReadOnly(m_safety->isReadOnly());
    });
    runtime->setSafetyReadOnly(m_safety->isReadOnly());
}

void EmergencyStopShellBinding::detach()
{
    m_stateSub.reset();
    m_runtime = nullptr;
    m_safety = nullptr;
    m_overlay.reset();
    m_attached = false;
}

EmergencyStopOverlay* EmergencyStopShellBinding::overlay() const
{
    return m_overlay.get();
}

bool EmergencyStopShellBinding::attachToHost()
{
    if (!m_runtime || !m_overlay)
        return false;

    QWidget* host = m_runtime->overlayHost();
    if (!host)
        return false;

    m_overlay->attachToWindow(host);
    m_attached = true;
    qInfo().noquote() << "[UiCad] Emergency stop overlay attached to UiShell host window";
    return true;
}

void EmergencyStopShellBinding::attachWhenHostReady()
{
    if (!m_runtime || !m_overlay || !m_safety)
        return;
    if (!attachToHost())
        return;

    m_stateSub = m_safety->subscribeChanged([this]() {
        if (m_runtime && m_safety)
            m_runtime->setSafetyReadOnly(m_safety->isReadOnly());
    });
    m_runtime->setSafetyReadOnly(m_safety->isReadOnly());
}
} // namespace CadUi
