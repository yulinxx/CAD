#include "Viewport3DAdapter.h"

#include "ToolpathXrayControl3D.h"
#include "UiCad/Ports/ViewDisplayState3D.h"

#include <QString>
#include <QWidget>

#include <utility>

// ---- 3D 视口实现：只在 adapter 内部 include ----
#include "UI/Render/UiViewport3D.h"   // Viewport3D

#if BUILD_UI3D
#include <memory>
#include "Engine3D/Selection/SelectionManager3D.h"
#include "UI/Render/RenderWidget3DAdapter.h"   // RenderWidget3DAdapter : IRenderer3D
#include "UI3D/Edit/SceneEditService3D.h"
#include "UI3D/Operation/OperationBus3D.h"
#include "UI3D/Service/SceneMonitor3D.h"
#include "UI3D/Render3D/RenderWidget3D.h"

// SceneEditService3D 在视口切换时会先清理旧视口上的回调。RenderWidget3D 随
// 中央控件销毁，销毁信号到达时虚表已回退到基类；直接回调会命中纯虚函数。
// 这层桥只转发到存活控件，视口销毁后自动退化为空实现，服务侧指针始终有效。
class RenderWidgetBridge3D final : public UI3D::IViewportScene3D,
                                   public UI3D::IViewportDisplay3D,
                                   public UI3D::IViewportTransform3D,
                                   public CadPorts::ToolpathXrayControl3D
{
public:
    RenderWidgetBridge3D(RenderWidget3D* widget, CadPorts::ViewDisplayState3D* state)
        : m_widget(widget), m_state(state)
    {
        // 新控件默认 grid/bbox/floor 全开；这里立刻应用跨视口保存的开关，
        // 否则切换 2D→3D 后共享 QAction 会被默认值重新勾上。
        applyDisplayState();
    }

    void detach() { m_widget = nullptr; }
    void setDisplayState(CadPorts::ViewDisplayState3D* state)
    {
        m_state = state;
        applyDisplayState();
    }
    void applyDisplayState()
    {
        if (!m_widget || !m_state)
            return;
        m_widget->setWireframeMode(m_state->wireframe);
        m_widget->setShowGrid(m_state->showGrid);
        m_widget->setShowBBox(m_state->showBBox);
        m_widget->setShowFloor(m_state->showFloor);
        m_widget->setToolpathXrayEnabled(m_state->toolpathXray);
    }
    RenderWidget3D* widget() const { return m_widget; }

    // ---- IViewportCamera3D ----
    Camera3D& camera() override { return m_widget ? m_widget->camera() : m_dummyCamera; }
    void resetView() override { if (m_widget) m_widget->resetView(); }
    void fitAll() override { if (m_widget) m_widget->fitAll(); }
    bool worldToScreen(const Ut::Vec3f& world, QPointF& outScreen) const override
    {
        return m_widget ? m_widget->worldToScreen(world, outScreen) : false;
    }

    // ---- IViewportScene3D ----
    Eg::SelectionManager3D& selectionManager() override
    {
        return m_widget ? m_widget->selectionManager() : m_dummySelection;
    }
    const Eg::SelectionManager3D& selectionManager() const override
    {
        return m_widget ? m_widget->selectionManager() : m_dummySelection;
    }
    Eg::SceneManager3D* sceneManager() const override
    {
        return m_widget ? m_widget->sceneManager() : nullptr;
    }
    void markSceneDirty() override { if (m_widget) m_widget->markSceneDirty(); }
    void requestSceneUpdate() override { if (m_widget) m_widget->requestSceneUpdate(); }
    void selectByScreenRect(const QRect& rect, bool additive) override
    {
        if (m_widget) m_widget->selectByScreenRect(rect, additive);
    }
    Eg::Ray3f buildPickRay(int x, int y) const override
    {
        return m_widget ? m_widget->buildPickRay(x, y) : Eg::Ray3f{};
    }
    bool supportsMeshSurfacePick() const override
    {
        return m_widget ? m_widget->supportsMeshSurfacePick() : false;
    }
    void setMeshSurfacePickHandler(MeshSurfacePickHandler handler, void* ctx,
        MeshSurfacePickCancelHandler cancelHandler) override
    {
        if (m_widget) m_widget->setMeshSurfacePickHandler(handler, ctx, cancelHandler);
    }
    void setMeshSurfacePickActive(bool active) override
    {
        if (m_widget) m_widget->setMeshSurfacePickActive(active);
    }

    // ---- IViewportDisplay3D ----
    void setWireframeMode(bool enabled) override
    {
        if (m_state) m_state->wireframe = enabled;
        if (m_widget) m_widget->setWireframeMode(enabled);
    }
    bool isWireframeMode() const override
    {
        return m_state ? m_state->wireframe : (m_widget ? m_widget->isWireframeMode() : false);
    }
    void setShowGrid(bool visible) override
    {
        if (m_state) m_state->showGrid = visible;
        if (m_widget) m_widget->setShowGrid(visible);
    }
    bool isShowGrid() const override
    {
        return m_state ? m_state->showGrid : (m_widget ? m_widget->isShowGrid() : true);
    }
    void setShowBBox(bool visible) override
    {
        if (m_state) m_state->showBBox = visible;
        if (m_widget) m_widget->setShowBBox(visible);
    }
    bool isShowBBox() const override
    {
        return m_state ? m_state->showBBox : (m_widget ? m_widget->isShowBBox() : true);
    }
    void setShowFloor(bool visible) override
    {
        if (m_state) m_state->showFloor = visible;
        if (m_widget) m_widget->setShowFloor(visible);
    }
    bool isShowFloor() const override
    {
        return m_state ? m_state->showFloor : (m_widget ? m_widget->isShowFloor() : true);
    }
    void setViewPreset(Camera3D::ViewPreset preset) override { if (m_widget) m_widget->setViewPreset(preset); }
    void applyRenderSettings(const UI3D::RenderSettings3D& settings) override { if (m_widget) m_widget->applyRenderSettings(settings); }
    UI3D::RenderSettings3D renderSettings() const override { return m_widget ? m_widget->renderSettings() : UI3D::RenderSettings3D{}; }
    void setLighting(const UI3D::Lighting3D& lighting) override { if (m_widget) m_widget->setLighting(lighting); }
    UI3D::Lighting3D lighting() const override { return m_widget ? m_widget->lighting() : UI3D::Lighting3D{}; }
    QString glVersion() const override { return m_widget ? m_widget->glVersion() : QString(); }
    QString glVendor() const override { return m_widget ? m_widget->glVendor() : QString(); }
    QString glRenderer() const override { return m_widget ? m_widget->glRenderer() : QString(); }
    QString glslVersion() const override { return m_widget ? m_widget->glslVersion() : QString(); }

    // ---- ToolpathXrayControl3D ----
    void setToolpathXrayEnabled(bool enabled) override
    {
        if (m_state) m_state->toolpathXray = enabled;
        if (m_widget) m_widget->setToolpathXrayEnabled(enabled);
    }
    bool isToolpathXrayEnabled() const override
    {
        return m_state ? m_state->toolpathXray : (m_widget ? m_widget->isToolpathXrayEnabled() : false);
    }

    // ---- IViewportTransform3D ----
    void setTransformMode(Eg::TransformMode mode) override
    {
        if (m_widget) m_widget->setTransformMode(mode);
    }
    Eg::TransformMode getTransformMode() const override
    {
        return m_widget ? m_widget->getTransformMode() : Eg::TransformMode::None;
    }
    void setTransformUndoHandler(TransformUndoHandler handler, void* ctx) override
    {
        if (m_widget) m_widget->setTransformUndoHandler(handler, ctx);
    }
    void setDocumentModifiedHandler(DocumentModifiedHandler handler, void* ctx) override
    {
        if (m_widget) m_widget->setDocumentModifiedHandler(handler, ctx);
    }

private:
    RenderWidget3D* m_widget = nullptr;
    CadPorts::ViewDisplayState3D* m_state = nullptr;
    // 视口销毁后仍可能被服务读取；用空对象兜底，保证引用返回值合法。
    Camera3D m_dummyCamera;
    Eg::SelectionManager3D m_dummySelection;
};
#else
class RenderWidgetBridge3D
{
public:
    void detach() {}
    void setDisplayState(CadPorts::ViewDisplayState3D*) {}
};
#endif

namespace CadPorts
{
    Viewport3DAdapter::Viewport3DAdapter(QWidget* parent)
    {
        // 适配器不是 QObject；用独立上下文接视口销毁信号。外壳切换中心视图时
        // 会先 delete 旧 Viewport3D，必须在它销毁前把编辑服务上的指针解绑，
        // 否则下一次 bindRenderWidget 会先解引用旧控件。
        m_lifetimeGuard = std::make_unique<QObject>();
        m_vp = new Viewport3D(parent);
        QObject::connect(m_vp, &QObject::destroyed, m_lifetimeGuard.get(), [this]() {
            // 先把桥置空，再让服务解绑：解绑时会清理旧视口回调，
            // 此时 RenderWidget3D 已进入析构，只能由桥的安全空实现承接。
            if (m_renderBridge)
                m_renderBridge->detach();
            unbindSceneEditService();
            m_positionConnection = QMetaObject::Connection();
            m_selectionCountConnection = QMetaObject::Connection();
            m_vp = nullptr;
        });
#if BUILD_UI3D
        // setRenderer 内部会用 Viewport3D 自身完成 initialize；
        // 不能再传 nullptr，否则适配器会丢掉父控件。
        m_vp->setRenderer(std::make_unique<RenderWidget3DAdapter>());
        // 渲染控件的选择回调只给主选中 id；这里只把它当“变了”的触发信号，
        // 真正的选择集由 SelectionService3D 从场景读取。
        m_vp->setSelectionCallback([this](const QString&) {
            if (m_selectionChangedCallback)
                m_selectionChangedCallback();
        });
#endif
    }

    Viewport3DAdapter::~Viewport3DAdapter()
    {
        if (m_sceneChangedConnection)
            QObject::disconnect(m_sceneChangedConnection);
        if (m_positionConnection)
            QObject::disconnect(m_positionConnection);
        if (m_selectionCountConnection)
            QObject::disconnect(m_selectionCountConnection);
        m_positionCallback = nullptr;
        m_position3DCallback = nullptr;
        m_selectionCountCallback = nullptr;
        m_selectionChangedCallback = nullptr;
        // Viewport3D 的选择回调是 std::function，捕获了 this；适配器先销毁时必须清空。
        if (m_vp)
            m_vp->setSelectionCallback({});
        unbindSceneEditService();
    }

    QWidget* Viewport3DAdapter::widget() { return m_vp; }

    void Viewport3DAdapter::resetView() { if (m_vp) m_vp->resetCamera(); }
    void Viewport3DAdapter::zoomToSelection() { if (m_vp) m_vp->fitAll(); }

    void Viewport3DAdapter::setSceneDocument3D(SceneDocument3D* document)
    {
        m_sceneDocument = document;
#if BUILD_UI3D
        if (m_vp && m_sceneDocument)
            m_vp->setSceneDocument(m_sceneDocument);
#endif
    }

    void Viewport3DAdapter::setCameraController3D(CameraController3D* controller)
    {
        m_cameraController = controller;
#if BUILD_UI3D
        if (m_vp && m_cameraController)
            m_vp->setCameraController(m_cameraController);
#endif
    }

    void Viewport3DAdapter::setDisplayState3D(ViewDisplayState3D* state)
    {
        m_displayState = state;
#if BUILD_UI3D
        // 渲染桥可能已存在（重复注入/重绑），立即把持久状态应用到当前控件。
        if (m_renderBridge)
            m_renderBridge->setDisplayState(m_displayState);
#endif
    }

    void Viewport3DAdapter::setSceneEditService3D(SceneEditService3D* service)
    {
#if BUILD_UI3D
        if (m_sceneEditService == service && m_renderBridge)
        {
            // 重复注入是幂等的；顺手重装 gizmo 回调，覆盖工具重建后的状态。
            m_sceneEditService->installGizmoUndoHandler();
            attachRenderCallbacks();
            return;
        }

        unbindSceneEditService();
        m_sceneEditService = service;
        if (!service || !m_vp)
            return;

        auto* renderer = dynamic_cast<RenderWidget3DAdapter*>(m_vp->renderer());
        RenderWidget3D* widget = renderer ? renderer->widget() : nullptr;
        if (!widget)
            return;

        m_renderBridge = std::make_unique<RenderWidgetBridge3D>(widget, m_displayState);
        service->bindRenderWidget(m_renderBridge.get());
        // bind 只保存回调上下文；gizmo 拖动结束的撤销命令由这里显式安装。
        service->installGizmoUndoHandler();

        if (m_operationBus3D)
            m_operationBus3D->context().renderWidget = m_renderBridge.get();

        if (m_contextMenuHandler && !m_contextMenuConnection)
        {
            m_contextMenuConnection = QObject::connect(
                widget, &RenderWidget3D::sigContextMenuRequested, m_lifetimeGuard.get(),
                [this](const QPoint& globalPos) {
                    if (m_contextMenuHandler)
                        m_contextMenuHandler(globalPos);
                });
        }
        attachRenderCallbacks();
#else
        (void)service;
#endif
    }

    void Viewport3DAdapter::setSceneMonitor3D(SceneMonitor3D* monitor)
    {
#if BUILD_UI3D
        if (m_sceneChangedConnection)
            QObject::disconnect(m_sceneChangedConnection);
        m_sceneChangedConnection = QMetaObject::Connection();
        if (!monitor)
            return;
        m_sceneChangedConnection = QObject::connect(
            monitor, &SceneMonitor3D::sceneChanged, m_lifetimeGuard.get(), [this]() {
                // 渲染桥只在编辑服务绑定后存在；视口销毁后桥已置空，这里自然跳过。
                if (m_renderBridge)
                    m_renderBridge->markSceneDirty();
            });
#else
        (void)monitor;
#endif
    }

    void Viewport3DAdapter::setOperationBus3D(OperationBus3D* bus)
    {
#if BUILD_UI3D
        m_operationBus3D = bus;
        if (m_operationBus3D)
            m_operationBus3D->context().renderWidget = m_renderBridge ? m_renderBridge.get() : nullptr;
#else
        (void)bus;
#endif
    }

    void Viewport3DAdapter::unbindSceneEditService()
    {
#if BUILD_UI3D
        if (m_positionConnection)
            QObject::disconnect(m_positionConnection);
        if (m_selectionCountConnection)
            QObject::disconnect(m_selectionCountConnection);
        m_positionConnection = QMetaObject::Connection();
        m_selectionCountConnection = QMetaObject::Connection();
        // 顺序 + 生命周期：
        //   1) 先解除对 renderWidget 的外部引用（scene edit + operation bus）；
        //   2) 再清空 raw m_operationBus3D，避免 m_operationBus3D 已被 Viewport3DServices 析构后访问；
        //   3) 最后 m_renderBridge.reset()。
        // 不在析构期依赖 m_operationBus3D 仍存活；m UI/OperationBus3D 不动。
        if (m_sceneEditService && m_renderBridge)
            m_sceneEditService->bindRenderWidget(nullptr);
        if (m_operationBus3D)
            m_operationBus3D->context().renderWidget = nullptr;
        m_operationBus3D = nullptr;
#endif
        m_renderBridge.reset();
    }

    void Viewport3DAdapter::setPositionCallback(PositionCallback callback)
    {
        m_positionCallback = std::move(callback);
        if (m_positionConnection)
            QObject::disconnect(m_positionConnection);
        m_positionConnection = QMetaObject::Connection();
        attachRenderCallbacks();
    }

    void Viewport3DAdapter::setPosition3DCallback(Position3DCallback callback)
    {
        m_position3DCallback = std::move(callback);
        // 与二维回调同一条信号：换回调必须重连，否则 lambda 里读到的是旧函数对象。
        if (m_positionConnection)
            QObject::disconnect(m_positionConnection);
        m_positionConnection = QMetaObject::Connection();
        attachRenderCallbacks();
    }

    void Viewport3DAdapter::setSelectionCountCallback(SelectionCountCallback callback)
    {
        m_selectionCountCallback = std::move(callback);
        if (m_selectionCountConnection)
            QObject::disconnect(m_selectionCountConnection);
        m_selectionCountConnection = QMetaObject::Connection();
        attachRenderCallbacks();
        // 与 2D 契约一致：注册时立即补一次当前值，避免晚建面板显示为空。
        if (m_selectionCountCallback)
            m_selectionCountCallback(currentSelectionCount());
    }

    int Viewport3DAdapter::currentSelectionCount() const
    {
#if BUILD_UI3D
        if (m_renderBridge)
            return static_cast<int>(m_renderBridge->selectionManager().selectionCount());
#endif
        return 0;
    }

    void Viewport3DAdapter::attachRenderCallbacks()
    {
#if BUILD_UI3D
        RenderWidget3D* widget = m_renderBridge ? m_renderBridge->widget() : nullptr;
        if (!widget)
            return;

        // 坐标回写：3D 有三维坐标就优先走三维通道，二维回调只在没人注册三维时
        // 兜底（老调用方仍按「(x, y) mm」显示）。两者同时接会让状态栏每帧被
        // 写两次、维度和文案互相打架，所以这里必须二选一。
        if ((m_positionCallback || m_position3DCallback) && !m_positionConnection)
        {
            m_positionConnection = QObject::connect(
                widget, &RenderWidget3D::sigCursorWorldPosition, m_lifetimeGuard.get(),
                [this](float x, float y, float z, bool valid) {
                    if (m_position3DCallback)
                    {
                        m_position3DCallback(x, y, z, valid);
                        return;
                    }
                    if (valid && m_positionCallback)
                        m_positionCallback(x, y);
                });
        }

        if (m_selectionCountCallback && !m_selectionCountConnection)
        {
            m_selectionCountConnection = QObject::connect(
                widget, &RenderWidget3D::sigSelectionChanged, m_lifetimeGuard.get(),
                [this](const Eg::AprMeshEntity** /*entities*/, int count) {
                    if (m_selectionCountCallback)
                        m_selectionCountCallback(count);
                });
        }
#endif
    }

    void Viewport3DAdapter::setSelectionChangedCallback(SelectionChangedCallback callback)
    {
        m_selectionChangedCallback = std::move(callback);
    }

    void Viewport3DAdapter::setContextMenuHandler(std::function<void(const QPoint&)> handler)
    {
        m_contextMenuHandler = std::move(handler);
        if (m_contextMenuConnection)
            QObject::disconnect(m_contextMenuConnection);
        m_contextMenuConnection = QMetaObject::Connection();
#if BUILD_UI3D
        if (!m_vp)
            return;
        auto* renderer = dynamic_cast<RenderWidget3DAdapter*>(m_vp->renderer());
        RenderWidget3D* widget = renderer ? renderer->widget() : nullptr;
        if (widget && m_contextMenuHandler)
        {
            m_contextMenuConnection = QObject::connect(
                widget, &RenderWidget3D::sigContextMenuRequested, m_lifetimeGuard.get(),
                [this](const QPoint& globalPos) {
                    if (m_contextMenuHandler)
                        m_contextMenuHandler(globalPos);
                });
        }
#else
        (void)handler;
#endif
    }

    // 3D 无绘图/测量会话与活动工具：显式返回 unsupported，不再用空实现掩盖缺失。
    bool Viewport3DAdapter::setDrawingEnabled(bool /*enabled*/) { return false; }
    bool Viewport3DAdapter::setMeasureMode(bool /*enabled*/) { return false; }
    bool Viewport3DAdapter::setActiveTool(const QString& /*toolName*/) { return false; }

    Viewport3D* Viewport3DAdapter::raw() const { return m_vp; }
}  // namespace CadPorts
