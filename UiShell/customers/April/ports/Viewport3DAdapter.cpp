#include "Viewport3DAdapter.h"

#include <QString>
#include <QWidget>

#include <utility>

// ---- AprilUi 3D 视口：只在 adapter 内部 include ----
#include "UI/Render/UiViewport3D.h"   // Viewport3D

#if BUILD_UI3D
#include <memory>
#include "UI/Render/RenderWidget3DAdapter.h"   // RenderWidget3DAdapter : IRenderer3D
#endif

namespace Apr
{
    Viewport3DAdapter::Viewport3DAdapter(QWidget* parent)
    {
        m_vp = new Viewport3D(parent);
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

    Viewport3DAdapter::~Viewport3DAdapter() = default;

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

    void Viewport3DAdapter::setSelectionChangedCallback(SelectionChangedCallback callback)
    {
        m_selectionChangedCallback = std::move(callback);
    }

    // 3D 无直接“绘制/测量”；保留 port，不转发未知命令。
    void Viewport3DAdapter::setDrawingEnabled(bool /*enabled*/) {}
    void Viewport3DAdapter::setMeasureMode(bool /*enabled*/) {}
    bool Viewport3DAdapter::setActiveTool(const QString& /*toolName*/) { return false; }

    Viewport3D* Viewport3DAdapter::raw() const { return m_vp; }
}  // namespace Apr
