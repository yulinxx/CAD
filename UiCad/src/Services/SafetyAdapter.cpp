#include "Services/SafetyAdapter.h"

namespace CadUi
{
SafetyAdapter::SafetyAdapter(StateCallback isReadOnly, SetCallback setReadOnly)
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

QObject* SafetyAdapter::stateNotifier()
{
    return m_notifier ? m_notifier() : nullptr;
}
} // namespace CadUi
