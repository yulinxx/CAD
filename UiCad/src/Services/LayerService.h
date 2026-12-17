#pragma once

#include "UiCad/Layers.h"

class ApplicationCompositionRoot;

namespace CadUi
{
class LayerService final : public ILayerService
{
public:
    explicit LayerService(ApplicationCompositionRoot& root);

    QObject* changeNotifier() override;
    int currentLayerId() const override;
    bool setCurrentLayer(int layerId) override;
    bool applyLayerActivation(int layerId) override;
    void openLayerManager(QWidget* parent) override;

private:
    ApplicationCompositionRoot& m_root;
};
} // namespace CadUi
