#include "EmergencyStopShellBinding.h"

#include "UiShell/Assembly/IShellRuntime.h"

#include "UiCad/Safety.h"
#include "../../../../UiCad/src/UI/Safety/EmergencyStopController.h"
#include "../../../../UiCad/src/UI/Safety/EmergencyStopFeature.h"
#include "EmergencyStopOverlay.h"
#include "UI2D/Operation/OperationBus.h"

#include <QTimer>

namespace Apr
{
    EmergencyStopShellBinding::EmergencyStopShellBinding(QObject* parent)
        : QObject(parent)
    {
    }

    EmergencyStopShellBinding::~EmergencyStopShellBinding()
    {
        detach();
    }

    void EmergencyStopShellBinding::attach(AA::IShellRuntime* runtime,
                                           EmergencyStopController* safety,
                                           OperationBus* bus)
    {
        detach();

        if (!EmergencyStopFeature::kEnabled)
            return;

        if (!runtime || !safety || !bus)
        {
            qCritical().noquote() << "[April] Emergency stop overlay not created: runtime, controller or OperationBus is not ready";
            return;
        }

        m_runtime = runtime;
        m_safety = safety;
        m_overlay = std::make_unique<EmergencyStopOverlay>(safety,
            [bus]() { bus->run(OperationId::Laser_EmergencyStop); },
            [bus]() { bus->run(OperationId::Laser_StartProcess); });

        // bindRuntime() 早于 attachWindow()：宿主窗口可能还不存在，等一轮事件循环再挂。
        if (!attachToHost())
        {
            QTimer::singleShot(0, this, [this]() { attachWhenHostReady(); });
            return;
        }

        m_stateConnection = QObject::connect(safety, &EmergencyStopController::stateChanged, safety,
            [this]() {
                if (m_runtime && m_safety)
                    m_runtime->setSafetyReadOnly(m_safety->isReadOnly());
            });
        runtime->setSafetyReadOnly(safety->isReadOnly());
    }

    void EmergencyStopShellBinding::detach()
    {
        m_runtime = nullptr;
        m_safety = nullptr;
        if (m_stateConnection)
        {
            QObject::disconnect(m_stateConnection);
            m_stateConnection = {};
        }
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
        qInfo().noquote() << "[April] Emergency stop overlay attached to UiShell host window";
        return true;
    }

    void EmergencyStopShellBinding::attachWhenHostReady()
    {
        if (!m_runtime || !m_overlay || !m_safety)
            return;
        if (!attachToHost())
            return;

        m_stateConnection = QObject::connect(m_safety, &EmergencyStopController::stateChanged, m_safety,
            [this]() {
                if (m_runtime && m_safety)
                    m_runtime->setSafetyReadOnly(m_safety->isReadOnly());
            });
        m_runtime->setSafetyReadOnly(m_safety->isReadOnly());
    }
}  // namespace Apr
