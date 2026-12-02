#pragma once

#include "ICadViewport.h"

class Viewport3D;          // AprilUi；只在 .cpp 里 include
class SceneDocument3D;     // UI3D；只在 .cpp 里 include
class CameraController3D;  // UI3D；只在 .cpp 里 include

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

        Viewport3D* raw() const;

    private:
        Viewport3D* m_vp = nullptr;
        SceneDocument3D* m_sceneDocument = nullptr;
        CameraController3D* m_cameraController = nullptr;
        SelectionChangedCallback m_selectionChangedCallback;
    };
}  // namespace Apr
