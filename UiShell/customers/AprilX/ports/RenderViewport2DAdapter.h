#pragma once
#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif
#if APRILX_WITH_CAD_APPLICATION

#include <QObject>
#include <QPoint>

#include <functional>
#include <memory>

#include "UiShell/Export.h"
#include "ICadViewport.h"

class RenderViewport2D;   // AprilUi；只在 .cpp 里 include
class SceneDocument2D;    // AprilUi/AprilCore；不暴露 raw 给 UiShell
class OperationBus;       // UI2D/AprilCore
class ISelectionService;  // AprilUi/AprilCore
class LayerManager;       // Engine2D
class QtLayerManagerBridge;  // UI2D
class ViewportActionHub;  // UI2D 服务；视图命令（zoom_in 等）的活动视口指针

namespace AprX
{
    // 把 AprilUi::RenderViewport2D 藏在 port 后面；UI 不 include 它。
    class UI_CUSTOMER_API RenderViewport2DAdapter final : public ICadViewport
    {
    public:
        explicit RenderViewport2DAdapter(QWidget* parent = nullptr);
        ~RenderViewport2DAdapter() override;

        QWidget* widget() override;
        void setPositionCallback(PositionCallback callback) override;
        void setActiveToolCallback(ActiveToolCallback callback) override;
        void setPanModeChangedCallback(PanModeChangedCallback callback) override;
        void setSelectionCountCallback(SelectionCountCallback callback) override;
        bool supportsDrawing() const override { return true; }
        bool supportsMeasure() const override { return true; }
        bool supportsActiveTool() const override { return true; }
        void resetView() override;
        void zoomToSelection() override;
        bool setDrawingEnabled(bool enabled) override;
        bool setMeasureMode(bool enabled) override;
        bool setActiveTool(const QString& toolName) override;

        // 算法层注入（adapter 内部转发到 RenderViewport2D；UI/UiShell 不接触 raw）。
        void setSceneDocument2D(::SceneDocument2D* document);
        void setOperationBus(::OperationBus* bus);
        void setSelectionService(::ISelectionService* service);
        void setLayerManager(::LayerManager* manager);
        // 图层显隐/顺序变化必须直达视口：LayerManager 的 notifySceneChanged 只产生
        // 图元级 dirty，隐藏层已上传的几何不会被增量刷新剔除，换序也不会重排 z-order。
        void setLayerManagerBridge(::QtLayerManagerBridge* bridge);
        void initializeTools();

        // 把当前视口登记为视图命令中枢的活动视口；adapter 析构时自动撤销。
        // 没有这一步，菜单里的 view.zoom_in/zoom_out/... 会命中空指针而不生效。
        void bindViewportActionHub(::ViewportActionHub* hub);
        void setContextMenuHandler(std::function<void(const QPoint&)> handler);

        RenderViewport2D* raw() const;   // 仅 adapter 内部/测试；不暴露给 UiShell

    private:
        RenderViewport2D* m_vp = nullptr;
        // 视口控件随中央视图重建被 Qt 销毁；适配器可能还活着（workbench 持有到下次创建），
        // 必须在销毁信号里把 m_vp 置空，避免后续 cadViewport()->setActiveTool() 解引用悬空指针。
        std::unique_ptr<QObject> m_lifetimeGuard;
        ::ViewportActionHub* m_actionHub = nullptr;
        // 中枢可能先于适配器销毁（组合根先于工作台析构）；监听 destroyed 清空裸指针。
        QMetaObject::Connection m_actionHubGuard;
        // M6 生产路径接管工具提交的图元：RenderViewport2D 只发信号，
        // 由 adapter 接到文档的 SceneEditService（旧 Workbench2D 里做过这件事）。
        QMetaObject::Connection m_entitySubmitConnection;
        ActiveToolCallback m_activeToolCallback;
        QMetaObject::Connection m_activeToolConnection;
        PanModeChangedCallback m_panModeChangedCallback;
        QMetaObject::Connection m_panModeChangedConnection;
        SelectionCountCallback m_selectionCountCallback;
        QMetaObject::Connection m_selectionCountConnection;
        ::QtLayerManagerBridge* m_layerBridge = nullptr;
        QMetaObject::Connection m_layerVisibilityConnection;
        QMetaObject::Connection m_layerOrderConnection;
        QMetaObject::Connection m_layerRemovedConnection;
        std::function<void(const QPoint&)> m_contextMenuHandler;
        QMetaObject::Connection m_contextMenuConnection;
    };
}  // namespace AprX
#endif  // APRILX_WITH_CAD_APPLICATION
