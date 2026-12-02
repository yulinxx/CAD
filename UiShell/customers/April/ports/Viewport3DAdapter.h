#pragma once

#include "ICadViewport.h"

#include <functional>
#include <memory>

#include <QMetaObject>
#include <QPoint>

class QObject;
class Viewport3D;              // AprilUi；只在 .cpp 里 include
class SceneDocument3D;         // UI3D；只在 .cpp 里 include
class CameraController3D;      // UI3D；只在 .cpp 里 include
class SceneEditService3D;      // UI3D；只在 .cpp 里 include
class SceneMonitor3D;          // UI3D；只在 .cpp 里 include
class OperationBus3D;          // UI3D；只在 .cpp 里 include
class RenderWidgetBridge3D;    // 视口销毁后仍可安全调用的转发桥；只在 .cpp 里定义

namespace Apr
{
    // 把 AprilUi::Viewport3D 藏在 port 后面；UI 不 include 它。
    class Viewport3DAdapter final : public ICadViewport
    {
    public:
        explicit Viewport3DAdapter(QWidget* parent = nullptr);
        ~Viewport3DAdapter() override;

        QWidget* widget() override;
        void resetView() override;        // Viewport3D::resetCamera
        void zoomToSelection() override;  // Viewport3D::fitAll
        void setDrawingEnabled(bool enabled) override;
        void setMeasureMode(bool enabled) override;
        bool setActiveTool(const QString& toolName) override;
        void setSelectionChangedCallback(SelectionChangedCallback callback) override;

        // 工厂在创建后注入；必须在 setRenderer 之后调用，渲染控件才存在。
        void setSceneDocument3D(SceneDocument3D* document);
        void setCameraController3D(CameraController3D* controller);

        // gizmo/变换绑定：把渲染控件接到 3D 场景编辑服务上。
        // 同时安装变换 undo 回调；视口销毁前会自动解绑，避免服务持有悬空指针。
        void setSceneEditService3D(SceneEditService3D* service);
        // 场景变更监视：导入等绕过编辑服务的写入只会发出场景变更，视口必须据此重绘。
        void setSceneMonitor3D(SceneMonitor3D* monitor);
        void setOperationBus3D(OperationBus3D* bus);
        void setContextMenuHandler(std::function<void(const QPoint&)> handler);

        // 诊断用：3D 编辑服务是否已绑定到当前渲染控件。
        bool hasBoundRenderWidget() const { return m_renderBridge != nullptr; }

        Viewport3D* raw() const;

    private:
        void unbindSceneEditService();

        Viewport3D* m_vp = nullptr;
        SceneDocument3D* m_sceneDocument = nullptr;
        CameraController3D* m_cameraController = nullptr;
        SceneEditService3D* m_sceneEditService = nullptr;
        OperationBus3D* m_operationBus3D = nullptr;
        // 服务只持有桥，不直接持有 RenderWidget3D：视口销毁后桥转为空实现，
        // 避免下一次 bindRenderWidget 在虚表已析构的控件上调用纯虚函数。
        std::unique_ptr<RenderWidgetBridge3D> m_renderBridge;
        // 视口销毁信号需要上下文对象：适配器本身不是 QObject。
        std::unique_ptr<QObject> m_lifetimeGuard;
        SelectionChangedCallback m_selectionChangedCallback;
        std::function<void(const QPoint&)> m_contextMenuHandler;
        QMetaObject::Connection m_contextMenuConnection;
        QMetaObject::Connection m_sceneChangedConnection;
    };
}  // namespace Apr
