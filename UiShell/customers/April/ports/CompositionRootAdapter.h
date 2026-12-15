#pragma once

#include "IViewportServices.h"
#include "UiCad/Ports/DefaultViewportFactory.h"
#include "IPropertyPanelServices.h"
#include "ILayerPanelServices.h"
#include "ISelectionServices.h"

namespace CadUi
{
    class Services;
    class CompositionPorts;   // UiCad 内部迁移窄口；只在 .cpp include
}

namespace Eg
{
    class SceneManager;
    class SceneManager3D;
}

class SceneEditService3D;
class SceneMonitor3D;

namespace Apr
{
    // 低耦合 adapter：把 CadUi::Services 适配到客户层窄端口。
    // 组合根只见布尔就绪查询；属性面板只见 PropertyModel / IPropertyEditTarget；
    // 图层面板只见 LayerManager 快照与图层激活动作；
    // 面板选择刷新只见统一的选择变更订阅与选择集读写。
    class CompositionRootAdapter : public IViewportServices,
                                   public IPropertyPanelServices,
                                   public ILayerPanelServices,
                                   public ISelectionServices
    {
    public:
        explicit CompositionRootAdapter(CadUi::Services& services);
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

        // 当前视口形态：属性面板/场景树据此在 2D/3D 数据源之间切换。
        void setThreeD(bool is3D);
        bool isThreeD() const { return m_threeD; }

        // 3D 视口选择变化由渲染控件上报，适配层统一扇出到面板订阅者。
        void notifySelectionChanged();

        // 3D 场景访问：场景树绑定只读使用；不向 UiShell 暴露。
        Eg::SceneManager3D* sceneManager3D() const;
        SceneEditService3D* sceneEditService3D() const;
        SceneMonitor3D* sceneMonitor3D() const;

        CadPorts::IViewportFactory* viewportFactory() { return &m_viewportFactory; }
        IPropertyPanelServices* propertyPanelServices() { return this; }
        ILayerPanelServices* layerPanelServices() { return this; }
        ISelectionServices* selectionServices() { return this; }

    private:
        class SelectionObserver;
        class SelectionSubscription;
        struct SelectionRegistry;

        void ensureSelectionObserver();
        void notifySelectionHandlers();
        ISelectionService* currentSelectionService() const;

        CadUi::Services* m_services = nullptr;
        CadUi::CompositionPorts* m_ports = nullptr;
        CadPorts::DefaultViewportFactory m_viewportFactory;
        std::shared_ptr<SelectionRegistry> m_selectionRegistry;
        std::unique_ptr<SelectionObserver> m_selectionObserver;
        Eg::SceneManager* m_observedScene = nullptr;
        bool m_threeD = false;
    };
}  // namespace Apr
