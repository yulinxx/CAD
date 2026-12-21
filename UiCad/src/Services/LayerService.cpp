#include "Services/LayerService.h"

#include "Composition/ApplicationCompositionRoot.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/LayerEditService.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "UI/Services/ISelectionService.h"
#include "UI2D/Edit/QtLayerManagerBridge.h"
#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Operation/OperationId.h"

#include <QMetaObject>

#include <utility>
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

// 图层桥三信号（属性变更 / 显隐 / 删除）汇成一次通知；句柄析构即断开。
class LayerBridgeSubscription final : public ILayerSubscription
{
public:
    LayerBridgeSubscription(QtLayerManagerBridge* bridge, std::function<void()> handler)
    {
        m_connections.append(QObject::connect(bridge, &QtLayerManagerBridge::sigLayerChanged, bridge,
            [handler](int) { handler(); }));
        m_connections.append(QObject::connect(bridge, &QtLayerManagerBridge::sigLayerVisibilityChanged, bridge,
            [handler](int, bool) { handler(); }));
        m_connections.append(QObject::connect(bridge, &QtLayerManagerBridge::sigLayerRemoved, bridge,
            [handler](int) { handler(); }));
    }

    ~LayerBridgeSubscription() override
    {
        for (const QMetaObject::Connection& connection : m_connections)
            QObject::disconnect(connection);
    }

private:
    QList<QMetaObject::Connection> m_connections;
};
} // namespace

LayerService::LayerService(ApplicationCompositionRoot& root)
    : m_root(root)
{
}

std::unique_ptr<ILayerSubscription> LayerService::subscribeChanged(std::function<void()> handler)
{
    if (!handler)
        return {};
    QtLayerManagerBridge* bridge = m_root.layerManagerBridge();
    if (!bridge)
        return nullptr;
    return std::make_unique<LayerBridgeSubscription>(bridge, std::move(handler));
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
    (void)parent;
    // 图层管理对话框走既有 View_LayerManager 操作（组合根注册、持有本文档的
    // LayerEditService），避免在 Services 层新增绕过对话框端口的直接弹框。
    if (OperationBus* bus = m_root.operationBus())
        bus->run(OperationId::View_LayerManager, {}, OperationSource::Menu);
}
} // namespace CadUi
