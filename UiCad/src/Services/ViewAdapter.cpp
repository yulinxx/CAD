#include "Services/ViewAdapter.h"

#include "../ports/DefaultViewportFactory.h"

#include <cassert>

namespace CadUi
{
ViewAdapter::ViewAdapter(RefreshCallback refresh, ApplyCallback applyView)
    : m_refresh(std::move(refresh))
    , m_applyView(std::move(applyView))
{
}

void ViewAdapter::refresh(int documentId)
{
    if (m_refresh)
        m_refresh(documentId);
}

void ViewAdapter::applyView(const ViewRequest& request)
{
    if (m_applyView)
        m_applyView(request);
}

CadPorts::IViewportFactory& ViewAdapter::viewportFactory()
{
    assert(m_factory != nullptr && "ViewAdapter viewportFactory not configured");
    return *m_factory;
}

void ViewAdapter::setContextMenuHandler2D(std::function<void(const QPoint&)> handler)
{
    m_ctx2d = std::move(handler);
    if (auto* dvf = dynamic_cast<CadPorts::DefaultViewportFactory*>(m_factory))
        dvf->setContextMenuHandler2D(m_ctx2d);
}

void ViewAdapter::setContextMenuHandler3D(std::function<void(const QPoint&)> handler)
{
    m_ctx3d = std::move(handler);
    if (auto* dvf = dynamic_cast<CadPorts::DefaultViewportFactory*>(m_factory))
        dvf->setContextMenuHandler3D(m_ctx3d);
}

void ViewAdapter::setWorkbenchIdProvider(std::function<QString()> provider)
{
    m_workbenchIdProvider = std::move(provider);
}

bool ViewAdapter::isToggleEnabled(const QString& toggle) const
{
    return m_toggleQuery ? m_toggleQuery(toggle) : false;
}

void ViewAdapter::handleAction(const QString& action)
{
    if (m_actionHandler)
        m_actionHandler(action);
}

void ViewAdapter::setViewportFactory(CadPorts::IViewportFactory* factory)
{
    m_factory = factory;
}

void ViewAdapter::setToggleQuery(ToggleQuery query)
{
    m_toggleQuery = std::move(query);
}

void ViewAdapter::setActionHandler(ActionHandler handler)
{
    m_actionHandler = std::move(handler);
}

bool ViewAdapter::isAvailable() const
{
    return m_availableQuery ? m_availableQuery() : false;
}

bool ViewAdapter::isThreeD() const
{
    return m_threeD;
}

void ViewAdapter::setThreeD(bool threeD)
{
    m_threeD = threeD;
}

void ViewAdapter::setAvailableQuery(AvailableQuery query)
{
    m_availableQuery = std::move(query);
}
} // namespace CadUi
