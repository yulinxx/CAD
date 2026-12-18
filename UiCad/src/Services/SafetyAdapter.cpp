#include "Services/SafetyAdapter.h"

namespace CadUi
{
SafetyAdapter::SafetyAdapter(ReadOnlyCallback isReadOnly, SetCallback setReadOnly)
    : m_isReadOnly(std::move(isReadOnly))
    , m_setReadOnly(std::move(setReadOnly))
{
}

bool SafetyAdapter::isReadOnly() const
{
    return m_isReadOnly ? m_isReadOnly() : false;
}

void SafetyAdapter::setReadOnly(bool readOnly)
{
    if (m_setReadOnly)
        m_setReadOnly(readOnly);
}

void SafetyAdapter::triggerEmergencyStop()
{
    if (m_trigger)
        m_trigger();
    else
        setReadOnly(true);
}

bool SafetyAdapter::isAvailable() const
{
    return m_available ? m_available() : true;
}

SafetyState SafetyAdapter::state() const
{
    return m_state ? m_state() : SafetyState::Normal;
}

bool SafetyAdapter::canConfirmReset() const
{
    return m_canConfirmReset ? m_canConfirmReset() : false;
}

bool SafetyAdapter::confirmReset()
{
    return m_confirmReset ? m_confirmReset() : false;
}

bool SafetyAdapter::isPhysicalResetObserved() const
{
    return m_physicalResetObserved ? m_physicalResetObserved() : false;
}

bool SafetyAdapter::isMonitoringAvailable() const
{
    return m_monitoringAvailable ? m_monitoringAvailable() : false;
}

std::unique_ptr<ISafetySubscription> SafetyAdapter::subscribeChanged(std::function<void()> handler)
{
    if (!handler)
        return {};
    return m_subscribe ? m_subscribe(std::move(handler)) : nullptr;
}
} // namespace CadUi
