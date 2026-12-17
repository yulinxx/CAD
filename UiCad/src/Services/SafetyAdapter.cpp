#include "Services/SafetyAdapter.h"

#include <utility>

namespace CadUi
{
SafetyAdapter::SafetyAdapter(StateCallback isReadOnly, SetCallback setReadOnly)
    : m_isReadOnly(std::move(isReadOnly))
    , m_setReadOnly(std::move(setReadOnly))
{
}

bool SafetyAdapter::isReadOnly() const
{
    return m_isReadOnly();
}

void SafetyAdapter::setReadOnly(bool readOnly)
{
    m_setReadOnly(readOnly);
}
} // namespace CadUi
