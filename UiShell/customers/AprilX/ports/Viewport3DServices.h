#pragma once
#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif
#if APRILX_WITH_CAD_APPLICATION

#include "ViewDisplayState3D.h"

#include <memory>

namespace Eg
{
    class SceneManager3D;
}

class SceneDocument3D;
class CameraController3D;
class SceneEditService3D;
class SelectionService3D;
class SceneMonitor3D;
class UndoRedoManager3D;
class DocumentManager3D;
class BRepModelService3D;
class OperationBus3D;

namespace AprX
{
    // 3D 视口的文档/相机/编辑服务所有权（客户层）。
    // - SceneManager3D 由 AprilCore 组合根持有，这里只借用；
    // - 其余 3D 服务与视口工厂同寿命；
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
        Eg::SceneManager3D* sceneManager() const { return m_sceneManager; }
        SceneDocument3D* sceneDocument() const { return m_document.get(); }
        CameraController3D* cameraController() const { return m_camera.get(); }
        SceneEditService3D* sceneEditService() const { return m_sceneEditService.get(); }
        SelectionService3D* selectionService() const { return m_selectionService.get(); }
        SceneMonitor3D* sceneMonitor() const { return m_sceneMonitor.get(); }
        UndoRedoManager3D* undoRedoManager() const { return m_undoRedoManager.get(); }
        BRepModelService3D* brepModelService() const { return m_brepService.get(); }
        OperationBus3D* operationBus() const { return m_operationBus.get(); }

        // 跨视口存活的 3D 显示开关（wireframe/grid/bbox/floor）。
        // 视口控件重建时由 Viewport3DAdapter 应用，避免勾选态回到默认值。
        ViewDisplayState3D& displayState3D() { return m_displayState; }
        const ViewDisplayState3D& displayState3D() const { return m_displayState; }

    private:
        Eg::SceneManager3D* m_sceneManager = nullptr;
        // shared_ptr：允许在只前向声明的头文件里安全析构（删除器在 .cpp 内实例化）。
        std::shared_ptr<SceneDocument3D> m_document;
        std::shared_ptr<CameraController3D> m_camera;
        // 撤销命令与 SceneEditService3D 都借用 B-Rep 服务；声明在它们之前，
        // 确保析构时先释放借用方，再释放服务本身。
        // GeoModelCore 关闭时该类型只有前向声明，shared_ptr 的重置/析构
        // 不要求完整类型；删除器在 make_shared 处捕获。
        std::shared_ptr<BRepModelService3D> m_brepService;
        std::unique_ptr<UndoRedoManager3D> m_undoRedoManager;
        std::unique_ptr<DocumentManager3D> m_documentManager;
        std::unique_ptr<SceneEditService3D> m_sceneEditService;
        std::unique_ptr<SelectionService3D> m_selectionService;
        std::unique_ptr<SceneMonitor3D> m_sceneMonitor;
        std::unique_ptr<OperationBus3D> m_operationBus;
        ViewDisplayState3D m_displayState;
    };
}  // namespace AprX
#endif  // APRILX_WITH_CAD_APPLICATION
