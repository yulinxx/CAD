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
#include "Engine2D/Core/SceneNotifier.h"
#include "Engine2D/Edit/LayerEditService.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "UI/Services/ISelectionService.h"
#include "UI2D/Dlg/LayerManagerDialog.h"
#include "UI2D/Edit/QtLayerManagerBridge.h"

#include <QStringList>

#include <map>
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

    /// ISelectionService 的 POD 访问器：原样收集字符串 id，供面板展示模型使用。
    void collectSelectedIdString(const char* id, void* context)
    {
        if (id)
            static_cast<QStringList*>(context)->append(QString::fromUtf8(id));
    }
}  // namespace

namespace Apr
{
    CompositionRootAdapter::CompositionRootAdapter(ApplicationCompositionRoot& root)
        : m_root(&root)
    {
    }

    // ---- 选择通知：所有入口（场景树/视口/程序化）都走场景选择变更广播 ----

    struct CompositionRootAdapter::SelectionRegistry
    {
        std::map<int, std::function<void()>> handlers;
        int nextId = 0;
    };

    class CompositionRootAdapter::SelectionObserver final : public Eg::SceneNotifier::IObserver
    {
    public:
        explicit SelectionObserver(std::shared_ptr<SelectionRegistry> registry)
            : m_registry(std::move(registry))
        {
        }

        void onSelectionChanged() override
        {
            if (!m_registry)
                return;
            // 回调期间可能增删订阅，先拷贝一份再逐个通知。
            std::vector<std::function<void()>> handlers;
            handlers.reserve(m_registry->handlers.size());
            for (const auto& entry : m_registry->handlers)
                handlers.push_back(entry.second);
            for (const auto& handler : handlers)
            {
                if (handler)
                    handler();
            }
        }

    private:
        std::shared_ptr<SelectionRegistry> m_registry;
    };

    class CompositionRootAdapter::SelectionSubscription final : public ISelectionSubscription
    {
    public:
        SelectionSubscription(std::weak_ptr<SelectionRegistry> registry, int id)
            : m_registry(std::move(registry))
            , m_id(id)
        {
        }

        ~SelectionSubscription() override
        {
            if (auto registry = m_registry.lock())
                registry->handlers.erase(m_id);
        }

    private:
        std::weak_ptr<SelectionRegistry> m_registry;
        int m_id = 0;
    };

    CompositionRootAdapter::~CompositionRootAdapter()
    {
        // 观察者必须先于场景销毁注销；与 SceneTreeBinding 采用同一生命周期约定。
        if (m_observedScene && m_selectionObserver)
            m_observedScene->removeObserver(m_selectionObserver.get());
    }

    void CompositionRootAdapter::ensureSelectionObserver()
    {        if (m_selectionObserver)
            return;
        if (!m_root || !m_root->isBuilt())
            return;
        SceneEditService* sceneEdit = m_root->sceneEditService();
        Eg::SceneManager* scene = sceneEdit ? sceneEdit->sceneManager() : nullptr;
        if (!scene)
            return;

        m_selectionRegistry = std::make_shared<SelectionRegistry>();
        m_selectionObserver = std::make_unique<SelectionObserver>(m_selectionRegistry);
        scene->addObserver(m_selectionObserver.get());
        m_observedScene = scene;
    }

    std::unique_ptr<ISelectionSubscription> CompositionRootAdapter::subscribeSelectionChanged(
        std::function<void()> handler)
    {
        ensureSelectionObserver();
        if (!m_selectionRegistry)
            return {};
        const int id = ++m_selectionRegistry->nextId;
        m_selectionRegistry->handlers[id] = std::move(handler);
        return std::make_unique<SelectionSubscription>(m_selectionRegistry, id);
    }

    QStringList CompositionRootAdapter::selectedEntityIds() const
    {
        QStringList ids;
        ISelectionService* selection = (m_root && m_root->isBuilt()) ? m_root->selectionService() : nullptr;
        if (selection)
            selection->visitSelectedIds(&collectSelectedIdString, &ids);
        return ids;
    }

    void CompositionRootAdapter::setSelectedEntityIds(const QStringList& ids)
    {
        ISelectionService* selection = (m_root && m_root->isBuilt()) ? m_root->selectionService() : nullptr;
        if (!selection)
            return;

        std::vector<QByteArray> utf8;
        utf8.reserve(static_cast<size_t>(ids.size()));
        for (const QString& id : ids)
            utf8.push_back(id.toUtf8());

        if (utf8.empty())
        {
            selection->clear();
            return;
        }

        std::vector<const char*> raw;
        raw.reserve(utf8.size());
        for (const QByteArray& id : utf8)
            raw.push_back(id.constData());
        selection->selectMultiple(raw.data(), raw.size());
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
