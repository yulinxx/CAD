#pragma once

#include <memory>

#include "UiCad/Client/PanelServices.h"

namespace CadUi
{
class Services;

// 图层面板标准适配器：全部转发 Services::layers()。
class LayerPanelAdapter final : public ILayerPanel
{
public:
    explicit LayerPanelAdapter(Services& services);

    QWidget* createColorBar(QWidget* parent) override;
    int currentLayerId() const override;
    bool setCurrentLayer(int layerId) override;
    bool applyLayerActivation(int layerId) override;
    void openLayerManager(QWidget* parent) override;
    std::unique_ptr<ILayerSubscription> subscribeChanged(std::function<void()> handler) override;

private:
    Services& m_services;
};
} // namespace CadUi
