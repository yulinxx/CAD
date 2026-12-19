#include "Client/StandardPanelAdapters/LayerPanelAdapter.h"

#include "UiCad/Kit/Layers.h"
#include "UiCad/Services.h"

namespace CadUi
{
LayerPanelAdapter::LayerPanelAdapter(Services& services)
    : m_services(services)
{
}

QWidget* LayerPanelAdapter::createColorBar(QWidget* parent)
{
    return createLayerColorBar(parent, m_services);
}

int LayerPanelAdapter::currentLayerId() const
{
    return m_services.layers().currentLayerId();
}

bool LayerPanelAdapter::setCurrentLayer(int layerId)
{
    return m_services.layers().setCurrentLayer(layerId);
}

bool LayerPanelAdapter::applyLayerActivation(int layerId)
{
    return m_services.layers().applyLayerActivation(layerId);
}

void LayerPanelAdapter::openLayerManager(QWidget* parent)
{
    m_services.layers().openLayerManager(parent);
}

std::unique_ptr<ILayerSubscription> LayerPanelAdapter::subscribeChanged(std::function<void()> handler)
{
    return m_services.layers().subscribeChanged(std::move(handler));
}

std::unique_ptr<ILayerPanel> createLayerPanelAdapter(Services& services)
{
    return std::make_unique<LayerPanelAdapter>(services);
}
} // namespace CadUi
