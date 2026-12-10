#pragma once
#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif
#if APRILX_WITH_CAD_APPLICATION

#include "ICadViewport.h"
#include "Viewport3DServices.h"

#include <functional>

#include <QPoint>

class SceneDocument2D;
class OperationBus;
class ISelectionService;
class LayerManager;
class QtLayerManagerBridge;
class ViewportActionHub;

namespace Eg
{
    class SceneManager3D;
}

namespace AprX
{
    // 默认 2D/3D viewport factory：UI 只拿 AprX::ICadViewport。
    //   create2D -> AprX::RenderViewport2DAdapter (AprilUi::RenderViewport2D 藏后)
    //   create3D -> AprX::Viewport3DAdapter       (AprilUi::Viewport3D + RenderWidget3DAdapter 藏后)
    // 算法层注入留 adapter；UiShell 不知道 RenderViewport2D/Viewport3D。
    class DefaultViewportFactory final : public IViewportFactory
    {
    public:
        std::unique_ptr<ICadViewport> create2D(QWidget* parent) override;
        std::unique_ptr<ICadViewport> create3D(QWidget* parent) override;

        // 低耦合：服务来自 AprilCore；create2D 时转发给 RenderViewport2D（不暴露 raw 给 UiShell）。
        void setSceneDocument2D(::SceneDocument2D* document) { m_sceneDocument2D = document; }
        void setOperationBus(::OperationBus* bus) { m_operationBus = bus; }
        void setSelectionService(::ISelectionService* service) { m_selectionService = service; }
        void setLayerManager(::LayerManager* manager) { m_layerManager = manager; }
        void setLayerManagerBridge(::QtLayerManagerBridge* bridge) { m_layerManagerBridge = bridge; }
        // 视图命令中枢：create2D 后把新视口登记进去，菜单的 zoom/pan 命令才有落点。
        void setViewportActionHub(::ViewportActionHub* hub) { m_viewportActionHub = hub; }
        void setContextMenuHandler2D(std::function<void(const QPoint&)> handler) { m_contextMenuHandler2D = std::move(handler); }
        void setContextMenuHandler3D(std::function<void(const QPoint&)> handler) { m_contextMenuHandler3D = std::move(handler); }

        // 3D：文档/相机随工厂存活；创建视口时注入，避免切换 3D 得到空视口。
        void setSceneManager3D(::Eg::SceneManager3D* sceneManager) { m_services3D.setSceneManager(sceneManager); }

        // 3D 编辑/选择服务：组合根适配层按当前视口取用，不向 UiShell 暴露。
        Viewport3DServices& services3D() { return m_services3D; }
        const Viewport3DServices& services3D() const { return m_services3D; }

    private:
        ::SceneDocument2D* m_sceneDocument2D = nullptr;
        ::OperationBus* m_operationBus = nullptr;
        ::ISelectionService* m_selectionService = nullptr;
        ::LayerManager* m_layerManager = nullptr;
        ::QtLayerManagerBridge* m_layerManagerBridge = nullptr;
        ::ViewportActionHub* m_viewportActionHub = nullptr;
        std::function<void(const QPoint&)> m_contextMenuHandler2D;
        std::function<void(const QPoint&)> m_contextMenuHandler3D;
        Viewport3DServices m_services3D;
    };
}  // namespace AprX
#endif  // APRILX_WITH_CAD_APPLICATION
