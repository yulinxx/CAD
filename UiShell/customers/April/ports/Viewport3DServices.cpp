#include "Viewport3DServices.h"

#if BUILD_UI3D
#include "UI3D/Service/CameraController3D.h"
#include "UI3D/Service/SceneDocument3D.h"
#endif

namespace Apr
{
    Viewport3DServices::Viewport3DServices(Eg::SceneManager3D* sceneManager)
    {
        setSceneManager(sceneManager);
    }

    Viewport3DServices::~Viewport3DServices() = default;

    void Viewport3DServices::setSceneManager(Eg::SceneManager3D* sceneManager)
    {
        m_sceneManager = sceneManager;
        m_document.reset();
        m_camera.reset();

#if BUILD_UI3D
        if (!m_sceneManager)
            return;

        // 文档只借用组合根持有的 SceneManager3D；相机由渲染控件注入 Camera3D 后生效。
        m_document = std::make_shared<SceneDocument3D>(m_sceneManager);
        m_camera = std::make_shared<CameraController3D>();
#endif
    }
}  // namespace Apr
