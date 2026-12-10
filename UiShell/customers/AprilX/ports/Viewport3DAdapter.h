#pragma once
#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif
#if APRILX_WITH_CAD_APPLICATION

#include "UiShell/Export.h"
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

namespace AprX
{
    struct ViewDisplayState3D;

    // 把 AprilUi::Viewport3D 藏在 port 后面；UI 不 include 它。
    class UI_CUSTOMER_API Viewport3DAdapter final : public ICadViewport
    {
    public:
        explicit Viewport3DAdapter(QWidget* parent = nullptr);
        ~Viewport3DAdapter() override;

        QWidget* widget() override;
        void resetView() override;        // Viewport3D::resetCamera
        void zoomToSelection() override;  // Viewport3D::fitAll
        // 3D 没有绘图/测量会话与活动工具：能力查询返回 false，意图下发返回 false。
        bool supportsDrawing() const override { return false; }
        bool supportsMeasure() const override { return false; }
        bool supportsActiveTool() const override { return false; }
        bool setDrawingEnabled(bool enabled) override;
        bool setMeasureMode(bool enabled) override;
        bool setActiveTool(const QString& toolName) override;

        // 坐标/选中数量：3D 渲染控件有对应信号，能转发就转发。
        void setPositionCallback(PositionCallback callback) override;
        // 三维光标坐标：注册后二维回调自动让位（见 .cpp 的接线注释）。
        void setPosition3DCallback(Position3DCallback callback) override;
        void setSelectionCountCallback(SelectionCountCallback callback) override;
        void setSelectionChangedCallback(SelectionChangedCallback callback) override;

        // 工厂在创建后注入；必须在 setRenderer 之后调用，渲染控件才存在。
        void setSceneDocument3D(SceneDocument3D* document);
        void setCameraController3D(CameraController3D* controller);
        // 跨视口存活的显示开关；须在 setSceneEditService3D（创建渲染桥）之前注入。
        void setDisplayState3D(ViewDisplayState3D* state);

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
        // 渲染控件在编辑服务绑定后才存在；位置/选中数量回调要在每次绑定后重挂。
        void attachRenderCallbacks();
        int currentSelectionCount() const;

        Viewport3D* m_vp = nullptr;
        SceneDocument3D* m_sceneDocument = nullptr;
        CameraController3D* m_cameraController = nullptr;
        ViewDisplayState3D* m_displayState = nullptr;
        SceneEditService3D* m_sceneEditService = nullptr;
        OperationBus3D* m_operationBus3D = nullptr;
        // 服务只持有桥，不直接持有 RenderWidget3D：视口销毁后桥转为空实现，
        // 避免下一次 bindRenderWidget 在虚表已析构的控件上调用纯虚函数。
        std::unique_ptr<RenderWidgetBridge3D> m_renderBridge;
        // 视口销毁信号需要上下文对象：适配器本身不是 QObject。
        std::unique_ptr<QObject> m_lifetimeGuard;
        PositionCallback m_positionCallback;
        Position3DCallback m_position3DCallback;
        SelectionCountCallback m_selectionCountCallback;
        QMetaObject::Connection m_positionConnection;
        QMetaObject::Connection m_selectionCountConnection;
        SelectionChangedCallback m_selectionChangedCallback;
        std::function<void(const QPoint&)> m_contextMenuHandler;
        QMetaObject::Connection m_contextMenuConnection;
        QMetaObject::Connection m_sceneChangedConnection;
    };
}  // namespace AprX
#endif  // APRILX_WITH_CAD_APPLICATION
