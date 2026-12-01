#pragma once

#include "IViewportServices.h"
#include "DefaultViewportFactory.h"
#include "IPropertyPanelServices.h"
#include "ILayerPanelServices.h"
#include "ISelectionServices.h"

class ApplicationCompositionRoot;   // AprilCore；只在 .cpp include

namespace Eg
{
    class SceneManager;
}

namespace Apr
{
    // 低耦合 adapter：把 AprilCore::ApplicationCompositionRoot 适配到客户层窄端口。
    // 组合根只见布尔就绪查询；属性面板只见 PropertyModel / IPropertyEditTarget；
    // 图层面板只见 LayerManager 快照与图层激活动作；
    // 面板选择刷新只见统一的选择变更订阅与选择集读写。
    class CompositionRootAdapter : public IViewportServices,
                                   public IPropertyPanelServices,
                                   public ILayerPanelServices,
                                   public ISelectionServices
    {
    public:
        explicit CompositionRootAdapter(ApplicationCompositionRoot& root);
        ~CompositionRootAdapter() override;

        bool hasSceneDocument2D() const override;
        bool hasOperationBus() const override;
        bool hasUiServices() const override;

        // IPropertyPanelServices：属性面板只依赖模型 + 编辑目标窄接口
        PropertyModel buildPropertyModel(const QStringList& ids) const override;
        std::shared_ptr<IPropertyEditTarget> createEditTarget(const QStringList& ids) override;

        // ILayerPanelServices：色块面板只依赖图层快照与激活动作
        LayerManager* layerManager() override;
        QtLayerManagerBridge* layerManagerBridge() override;
        void setCurrentLayer(int layerId) override;
        void applyLayerActivation(int layerId) override;
        void openLayerManager(QWidget* parent) override;

        // ISelectionServices：统一选择通知与选择集读写
        std::unique_ptr<ISelectionSubscription> subscribeSelectionChanged(std::function<void()> handler) override;
        QStringList selectedEntityIds() const override;
        void setSelectedEntityIds(const QStringList& ids) override;

        IViewportFactory* viewportFactory() { return &m_viewportFactory; }
        IPropertyPanelServices* propertyPanelServices() { return this; }
        ILayerPanelServices* layerPanelServices() { return this; }
        ISelectionServices* selectionServices() { return this; }

    private:
        class SelectionObserver;
        class SelectionSubscription;
        struct SelectionRegistry;

        void ensureSelectionObserver();

        ApplicationCompositionRoot* m_root = nullptr;
        DefaultViewportFactory m_viewportFactory;
        std::shared_ptr<SelectionRegistry> m_selectionRegistry;
        std::unique_ptr<SelectionObserver> m_selectionObserver;
        Eg::SceneManager* m_observedScene = nullptr;
    };
}  // namespace Apr
