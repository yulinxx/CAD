#include "Client/StandardPanelAdapters/PropertyPanelAdapter.h"

#include "UiCad/Services.h"

namespace CadUi
{
PropertyPanelAdapter::PropertyPanelAdapter(Services& services)
    : m_services(services)
{
}

PropertyModel PropertyPanelAdapter::buildPropertyModel(const QStringList& ids) const
{
    return m_services.properties().buildPropertyModel(ids);
}

std::shared_ptr<IPropertyEditTarget> PropertyPanelAdapter::createEditTarget(const QStringList& ids)
{
    return m_services.properties().createEditTarget(ids);
}

std::unique_ptr<IPropertyPanel> createPropertyPanelAdapter(Services& services)
{
    return std::make_unique<PropertyPanelAdapter>(services);
}
} // namespace CadUi
