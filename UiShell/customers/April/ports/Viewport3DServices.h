#pragma once

#include <memory>

namespace Eg
{
    class SceneManager3D;
}

class SceneDocument3D;
class CameraController3D;

namespace Apr
{
    // 3D 视口的文档/相机所有权（客户层）。
    // - SceneManager3D 由 AprilCore 组合根持有，这里只借用；
    // - SceneDocument3D / CameraController3D 与视口工厂同寿命；
    // - BUILD_UI3D 关闭时保持空实现，调用方用 isValid() 判断。
    class Viewport3DServices final
    {
    public:
        explicit Viewport3DServices(Eg::SceneManager3D* sceneManager = nullptr);
        ~Viewport3DServices();

        Viewport3DServices(const Viewport3DServices&) = delete;
        Viewport3DServices& operator=(const Viewport3DServices&) = delete;

        // 换场景（同一组合根生命周期内通常只调用一次）。
        void setSceneManager(Eg::SceneManager3D* sceneManager);

        bool isValid() const { return m_document && m_camera; }
        SceneDocument3D* sceneDocument() const { return m_document.get(); }
        CameraController3D* cameraController() const { return m_camera.get(); }

    private:
        Eg::SceneManager3D* m_sceneManager = nullptr;
        // shared_ptr：允许在只前向声明的头文件里安全析构（删除器在 .cpp 内实例化）。
        std::shared_ptr<SceneDocument3D> m_document;
        std::shared_ptr<CameraController3D> m_camera;
    };
}  // namespace Apr
