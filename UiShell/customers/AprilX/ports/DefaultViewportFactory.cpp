#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif
#if APRILX_WITH_CAD_APPLICATION
#include "DefaultViewportFactory.h"

#include "RenderViewport2DAdapter.h"
#include "Viewport3DAdapter.h"

namespace AprX
{
    std::unique_ptr<ICadViewport> DefaultViewportFactory::create2D(QWidget* parent)
    {
        auto adapter = std::make_unique<RenderViewport2DAdapter>(parent);
        // 低耦合转发：AprilCore 服务 -> RenderViewport2D；不暴露 raw 给 UiShell。
        adapter->setSceneDocument2D(m_sceneDocument2D);
        adapter->setOperationBus(m_operationBus);
        adapter->setSelectionService(m_selectionService);
        adapter->setLayerManager(m_layerManager);
        adapter->setLayerManagerBridge(m_layerManagerBridge);
        adapter->initializeTools();
        // 登记活动视口：ViewOperationRegistry 的 zoom/pan 命令经中枢转发到这里。
        adapter->bindViewportActionHub(m_viewportActionHub);
        if (m_contextMenuHandler2D)
            adapter->setContextMenuHandler(m_contextMenuHandler2D);
        return adapter;
    }

    std::unique_ptr<ICadViewport> DefaultViewportFactory::create3D(QWidget* parent)
    {
        auto adapter = std::make_unique<Viewport3DAdapter>(parent);
        // 和 2D 一样在工厂里完成注入：没有文档/相机时 3D 只会是空视口。
        adapter->setSceneDocument3D(m_services3D.sceneDocument());
        adapter->setCameraController3D(m_services3D.cameraController());
        // 显示开关跨视口存活：须在渲染桥创建前注入，新控件才会沿用 grid 等状态。
        adapter->setDisplayState3D(&m_services3D.displayState3D());
        // 渲染控件必须在文档注入后才能创建；随后接上 3D 编辑服务，
        // 属性面板的 gizmo/变换撤销才会落到同一条 SceneEditService3D 上。
        adapter->setSceneEditService3D(m_services3D.sceneEditService());
        // 必须在编辑服务绑定之后：渲染桥由它创建，监视器回调才能转发到渲染控件。
        adapter->setSceneMonitor3D(m_services3D.sceneMonitor());
        adapter->setOperationBus3D(m_services3D.operationBus());
        if (m_contextMenuHandler3D)
            adapter->setContextMenuHandler(m_contextMenuHandler3D);
        return adapter;
    }
}  // namespace AprX
#endif  // APRILX_WITH_CAD_APPLICATION
