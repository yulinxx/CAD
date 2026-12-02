#include "Viewport3DServices.h"

#if BUILD_UI3D
#include "UI3D/Edit/SceneEditService3D.h"
#include "UI3D/Edit/UndoRedoManager3D.h"
#include "UI3D/Manager/DocumentManager3D.h"
#include "UI3D/Service/CameraController3D.h"
#include "UI3D/Service/SceneDocument3D.h"
#include "UI3D/Service/SceneMonitor3D.h"
#include "UI3D/Service/SelectionService3D.h"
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

        // 按依赖逆序释放：monitor → 选择 → 编辑 → 文档管理 → 撤销 → 文档/相机。
        // SceneEditService3D 析构时会从撤销管理器注销，因此必须先于管理器销毁。
        m_sceneMonitor.reset();
        m_selectionService.reset();
        m_sceneEditService.reset();
        m_documentManager.reset();
        m_undoRedoManager.reset();
        m_document.reset();
        m_camera.reset();

#if BUILD_UI3D
        if (!m_sceneManager)
            return;

        // 撤销栈/文档管理是 3D 编辑服务的依赖；属性面板的字段级编辑会经
        // SceneEditService3D 写入并生成撤销命令。
        m_undoRedoManager = std::make_unique<UndoRedoManager3D>();
        m_documentManager = std::make_unique<DocumentManager3D>();
        m_sceneEditService = std::make_unique<SceneEditService3D>(
            m_sceneManager, m_undoRedoManager.get(), m_documentManager.get());
        m_selectionService = std::make_unique<SelectionService3D>(m_sceneManager);

        // 场景变更监视器供场景树重建使用；SceneManager3D 的变更回调是单槽，
        // 因此由本类统一持有，场景树只订阅 monitor 的 Qt 信号。
        m_sceneMonitor = std::make_unique<SceneMonitor3D>(nullptr);
        m_sceneMonitor->watch(m_sceneManager);

        // 文档只借用组合根持有的 SceneManager3D；相机由渲染控件注入 Camera3D 后生效。
        m_document = std::make_shared<SceneDocument3D>(m_sceneManager);
        m_camera = std::make_shared<CameraController3D>();
#endif
    }
}  // namespace Apr
