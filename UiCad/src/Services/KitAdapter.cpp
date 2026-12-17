#include "Services/KitAdapter.h"

#include <utility>

namespace CadUi
{
KitAdapter::KitAdapter(AvailableCallback isAvailable)
    : m_isAvailable(std::move(isAvailable))
{
}

bool KitAdapter::isAvailable() const
{
    return m_isAvailable();
}
} // namespace CadUi
