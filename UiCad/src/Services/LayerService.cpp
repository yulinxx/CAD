#include "Services/LayerService.h"

#include "Composition/ApplicationCompositionRoot.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/LayerEditService.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "UI/Services/ISelectionService.h"
#include "UI2D/Dlg/LayerManagerDialog.h"

#include <vector>

namespace CadUi
{
namespace
{
void collectSelectedId(const char* id, void* user)
{
    if (!id || !user)
        return;
    auto* out = static_cast<std::vector<Eg::EntityId>*>(user);
    bool ok = false;
    const qlonglong value = QString::fromUtf8(id).toLongLong(&ok);
    if (ok)
        out->push_back(static_cast<Eg::EntityId>(value));
}
} // namespace

LayerService::LayerService(ApplicationCompositionRoot& root)
    : m_root(root)
{
}

QObject* LayerService::changeNotifier()
{
    return m_root.operationBus();
}

int LayerService::currentLayerId() const
{
    LayerManager* layers = m_root.layerManager();
    return layers ? layers->currentLayerId() : -1;
}

bool LayerService::setCurrentLayer(int layerId)
{
    LayerManager* layers = m_root.layerManager();
    return layers ? layers->setCurrentLayer(layerId) : false;
}

bool LayerService::applyLayerActivation(int layerId)
{
    LayerManager* layers = m_root.layerManager();
    ISelectionService* selection = m_root.selectionService();
    if (!layers || !selection)
        return false;

    std::vector<Eg::EntityId> selectedIds;
    selection->visitSelectedIds(&collectSelectedId, &selectedIds);

    if (selectedIds.empty())
    {
        if (auto* scene = layers->sceneManager())
        {
            scene->selectEntities(layers->getLayerEntities(layerId));
            return true;
        }
        return false;
    }

    if (auto* layerEdit = m_root.layerEditService())
    {
        layerEdit->assignEntitiesToLayer(selectedIds, layerId, "Move selected to layer");
        return true;
    }
    return false;
}

void LayerService::openLayerManager(QWidget* parent)
{
    LayerEditService* edit = m_root.layerEditService();
    if (!edit)
        return;
    LayerManagerDialog::showDialog(edit, parent, m_root.layerManagerBridge());
}
} // namespace CadUi
