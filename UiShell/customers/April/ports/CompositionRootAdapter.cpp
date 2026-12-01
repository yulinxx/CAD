#include "CompositionRootAdapter.h"

// ---- AprilCore ----
#include "Composition/ApplicationCompositionRoot.h"

#include <vector>

// ---- 属性面板算法产物：只在 adapter 内部引用，面板不见引擎/撤销细节 ----
#include "UI/Dlg/IPropertyEditTarget.h"
#include "UI2D/Service/EntityPropertyEditSession2D.h"

// ---- 图层面板：色块数据源与图层激活动作 ----
#include "Engine/EntityIdGenerator.h"
#include "Engine/EntityIdUtils.h"   // Eg::parseEntityId
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/LayerEditService.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "UI/Services/ISelectionService.h"
#include "UI2D/Dlg/LayerManagerDialog.h"
#include "UI2D/Edit/QtLayerManagerBridge.h"

#include <string>
#include <vector>

namespace
{
    std::vector<Eg::EntityId> toEntityIds(const QStringList& ids)
    {
        std::vector<Eg::EntityId> result;
        result.reserve(ids.size());
        for (const QString& id : ids)
        {
            bool ok = false;
            const qlonglong value = id.toLongLong(&ok);
            if (ok)
                result.push_back(static_cast<Eg::EntityId>(value));
        }
        return result;
    }

    /// ISelectionService 的 POD 访问器：把字符串 id 解析成引擎 EntityId。
    void collectSelectedId(const char* id, void* context)
    {
        auto* ids = static_cast<std::vector<Eg::EntityId>*>(context);
        if (!id)
            return;
        if (auto entityId = Eg::parseEntityId(std::string(id)))
            ids->push_back(*entityId);
    }
}  // namespace

namespace Apr
{
    CompositionRootAdapter::CompositionRootAdapter(ApplicationCompositionRoot& root)
        : m_root(&root)
    {
    }

    bool CompositionRootAdapter::hasSceneDocument2D() const
    {
        return m_root && m_root->isBuilt() && m_root->document2D() != nullptr;
    }

    bool CompositionRootAdapter::hasOperationBus() const
    {
        return m_root && m_root->isBuilt() && m_root->operationBus() != nullptr;
    }

    bool CompositionRootAdapter::hasUiServices() const
    {
        return m_root && m_root->isBuilt();
    }

    PropertyModel CompositionRootAdapter::buildPropertyModel(const QStringList& ids) const
    {
        // 会话每次按 id 重新解析图元；buildModel 不修改场景，也不需要编辑权限。
        SceneEditService* sceneEdit = (m_root && m_root->isBuilt()) ? m_root->sceneEditService() : nullptr;
        const EntityPropertyEditSession2D session(sceneEdit, toEntityIds(ids));
        return session.buildModel();
    }

    std::shared_ptr<IPropertyEditTarget> CompositionRootAdapter::createEditTarget(const QStringList& ids)
    {
        if (!m_root || !m_root->isBuilt())
            return {};
        return std::make_shared<EntityPropertyEditSession2D>(m_root->sceneEditService(), toEntityIds(ids));
    }

    LayerManager* CompositionRootAdapter::layerManager()
    {
        return (m_root && m_root->isBuilt()) ? m_root->layerManager() : nullptr;
    }

    QtLayerManagerBridge* CompositionRootAdapter::layerManagerBridge()
    {
        return (m_root && m_root->isBuilt()) ? m_root->layerManagerBridge() : nullptr;
    }

    void CompositionRootAdapter::setCurrentLayer(int layerId)
    {
        LayerManager* layers = layerManager();
        if (layers)
            layers->setCurrentLayer(layerId);
    }

    void CompositionRootAdapter::applyLayerActivation(int layerId)
    {
        LayerManager* layers = layerManager();
        ISelectionService* selection = (m_root && m_root->isBuilt()) ? m_root->selectionService() : nullptr;
        if (!layers || !selection)
            return;

        std::vector<Eg::EntityId> selectedIds;
        selection->visitSelectedIds(&collectSelectedId, &selectedIds);

        if (selectedIds.empty())
        {
            // 无选中：把该图层上的图元整批设为当前选择。
            if (auto* scene = layers->sceneManager())
                scene->selectEntities(layers->getLayerEntities(layerId));
            return;
        }

        // 有选中：移动到目标图层；锁定与类型约束由图层编辑服务统一拒绝。
        if (auto* layerEdit = (m_root && m_root->isBuilt()) ? m_root->layerEditService() : nullptr)
            layerEdit->assignEntitiesToLayer(selectedIds, layerId, "Move selected to layer");
    }

    void CompositionRootAdapter::openLayerManager(QWidget* parent)
    {
        if (!m_root || !m_root->isBuilt())
            return;
        LayerEditService* layerEdit = m_root->layerEditService();
        if (!layerEdit)
            return;
        LayerManagerDialog::showDialog(layerEdit, parent, m_root->layerManagerBridge());
    }
}  // namespace Apr
