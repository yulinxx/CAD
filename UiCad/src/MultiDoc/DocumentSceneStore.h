#pragma once

#include <QString>

#include <functional>
#include <memory>
#include <unordered_map>

#include "DocumentLifecycle.h"

namespace Eg
{
    class SceneManager;
    class SceneManager3D;
}

class SceneDocument2D;
class SceneEditService;
class UndoRedoManager;
class OperationBus;
class ISelectionService;
class SelectionService;
class LayerManager;
class LayerEditService;
class QtLayerManagerBridge;
class HardwareProfileManager;
class AlgorithmApplicationService;
class AlgorithmRunner;
class ImportService;
class ImportDispatcher;
class ExportDispatcher;
class ViewportActionHub;
class UnitManager;
class QWidget;

namespace Eg { class EntityClipboard; }
namespace Ui { class ViewCaptureService; }
#if BUILD_UI3D
namespace CadPorts { class Viewport3DServices; class DrawnEntity2DResultApplier; }
namespace Apr { class ArrayResultApplier; }
class AlgorithmApplicationService;
class AlgorithmRunner3D;
#endif

namespace CadUi
{
class IAlgorithmHost;
    class UndoRedoObserverBridge;

    // 具体命令注册器由组合层创建；场景核心只持有其寿命，避免耦合对话框/视口实现。
    struct DocumentExportRequestInternal
    {
        QString filePath;
        bool threeD = false;
        bool selectionOnly = false;
        bool overwrite = false;
    };

    struct IDocumentExportBinding
    {
        virtual ~IDocumentExportBinding() = default;
        virtual void exportFile(const DocumentExportRequestInternal&,
            const std::function<void(bool, const QString&)>& completion) = 0;
    };

    struct IDocumentOperationBindings : IDocumentExportBinding
    {
        virtual bool importFile(const QString&, QString* error) { Q_UNUSED(error); return false; }
        // 同 importFile，另经 workbenchId 返回导入实际落点工作台（"2D"/"3D"；未知为空）。
        virtual bool importFileWithResult(const QString& path, QString* error, QString* workbenchId)
        {
            if (workbenchId)
                workbenchId->clear();
            return importFile(path, error);
        }
        void exportFile(const DocumentExportRequestInternal& request,
            const std::function<void(bool, const QString&)>& completion) override
        {
            Q_UNUSED(request);
            if (completion)
                completion(false, QStringLiteral("Export is unavailable for this document."));
        }
    };

    struct DocumentSceneContext
    {
        DocumentSceneContext();
        ~DocumentSceneContext();

        DocumentLifecycle* lifecycle = nullptr;
        QString documentId;
        DocumentSceneContext(const DocumentSceneContext&) = delete;
        DocumentSceneContext& operator=(const DocumentSceneContext&) = delete;

        std::unique_ptr<Eg::SceneManager> scene2D;
        std::unique_ptr<HardwareProfileManager> hardwareProfile2D;
        std::unique_ptr<LayerManager> layerManager2D;
        std::unique_ptr<UndoRedoManager> undoRedo2D;
        std::unique_ptr<UndoRedoObserverBridge> undoObserver2D;
        std::unique_ptr<SceneEditService> sceneEdit2D;
        // 4g 批 0：按文档的 2D 落库 applier（算法结果经 documentId 解析到这里）。
        std::unique_ptr<CadPorts::DrawnEntity2DResultApplier> entity2DApplier;
        // 4g：按文档的阵列落库 applier（阵列 + 群组一条撤销）。
        std::unique_ptr<Apr::ArrayResultApplier> arrayApplier;
        std::unique_ptr<SelectionService> selectionService2D;
        std::unique_ptr<LayerEditService> layerEdit2D;
        std::unique_ptr<QtLayerManagerBridge> layerBridge2D;
        std::unique_ptr<SceneDocument2D> document2D;
        std::unique_ptr<AlgorithmApplicationService> algorithmService2D;
        std::unique_ptr<AlgorithmRunner> algorithmRunner2D;
        std::unique_ptr<OperationBus> operationBus2D;
        std::unique_ptr<IDocumentOperationBindings> operationBindings2D;
        std::unique_ptr<IDocumentExportBinding> exportBinding;
#if BUILD_UI3D
        std::unique_ptr<Eg::SceneManager3D> scene3D;
        std::unique_ptr<CadPorts::Viewport3DServices> services3D;
        std::unique_ptr<AlgorithmApplicationService> algorithmService3D;
        std::unique_ptr<AlgorithmRunner3D> algorithmRunner3D;
#endif
    };

    // 只打包跨文档共享的非场景服务；不得传入组合根或 root 场景。
    struct DocumentSharedServices
    {
        // 4g 批 0：算法宿主（由 CadServices 注入），逐文档操作绑定据此提交新算法服务。
        IAlgorithmHost* algorithmHost = nullptr;
        Eg::EntityClipboard* clipboard = nullptr;
        ViewportActionHub* viewportActionHub = nullptr;
        UnitManager* unitManager = nullptr;
        QWidget* parentWidget = nullptr;
        Ui::ViewCaptureService* captureService = nullptr;
        ImportDispatcher* importDispatcher = nullptr;
        ExportDispatcher* exportDispatcher = nullptr;
        std::function<std::unique_ptr<IDocumentOperationBindings>(DocumentSceneContext&)> createOperationBindings;
        // 工具操作由组合层转发到该文档当前视口；后台标签无视图时返回 false。
        std::function<bool(const QString& documentId, const QString& toolName)> activateTool;
    };

    // 按会话保存场景对象；视口与场景端口通过会话 id 解析对应上下文。
    class DocumentSceneStore
    {
    public:
        DocumentSceneStore();
        ~DocumentSceneStore();
        DocumentSceneStore(const DocumentSceneStore&) = delete;
        DocumentSceneStore& operator=(const DocumentSceneStore&) = delete;

        void setIdentitySource(const IDocumentIdentitySource* identity) { m_identity = identity; }
        bool identityContains(const QString& sessionId) const
        {
            return m_identity && m_identity->containsDocument(sessionId);
        }
        QString activeDocumentId() const { return m_identity ? m_identity->activeDocumentId() : QString(); }
        // 实时读取身份源维度：客户模型切换 2D/3D 时立即生效，不依赖异步状态缓存。
        bool isThreeD(const QString& sessionId) const
        {
            return m_identity && m_identity->isThreeD(sessionId);
        }
        bool isClosing(const QString& sessionId) const { return m_lifecycle.isClosing(sessionId); }
        void setSharedServices(const DocumentSharedServices& services) { m_shared = services; }
        const DocumentSharedServices& sharedServices() const { return m_shared; }
        void setAlgorithmHost(IAlgorithmHost* host) { m_shared.algorithmHost = host; }
        // 场景服务首次就绪后通知端口挂观察者；context 析构前再通知解绑。
        std::function<void(const QString&)> contextCreated;
        std::function<void(const QString&)> contextReleasing;
        std::function<void(const QString&)> context3DReady;
        std::function<void(const QString&, bool dirty)> documentDirtyChanged;
        // 应用退出时所有 Context 已过释放闸门；组合层收到后才能关闭主窗口并拆 root。
        std::function<void()> shutdownCompleted;

        // 进入应用退出：拒绝新 Context/命令，并把现存文档标记 closing。
        // 不直接删除 Context；视口拆除与算法结束仍由 DocumentLifecycleHost 闸门控制。
        void beginShutdown();
        bool isShuttingDown() const { return m_shuttingDown; }

        // 首次创建时登记生命周期；unknown/closing 返回 nullptr，禁止隐式重建。
        DocumentSceneContext* ensure2D(const QString& sessionId);
#if BUILD_UI3D
        DocumentSceneContext* ensure3D(const QString& sessionId);
#endif
        // 公开解析拒绝 closing/unknown，防止关闭后的迟到命令重建或写入场景。
        DocumentSceneContext* find(const QString& sessionId);
        const DocumentSceneContext* find(const QString& sessionId) const;
        DocumentSceneContext* findForTeardown(const QString& sessionId);
        DocumentSceneContext* activeContext();
        const DocumentSceneContext* activeContext() const;
        bool activeIsThreeD() const;
        // 单例填充协调器只跟随活动 2D 文档；切换前注销旧 edit 回调。
        void rebindActiveFillGeometry();
        void unbindFillGeometry();

        DocumentLifecycle* lifecycle(const QString& sessionId) const;
        DocumentLifecycleHost& lifecycleHost() { return m_lifecycle; }
        const DocumentLifecycleHost& lifecycleHost() const { return m_lifecycle; }

        void closeDocument(const QString& sessionId);
        void refreshDocumentDirty();
        void setViewportAttached(const QString& sessionId, bool attached);
        void markViewportDetached(const QString& sessionId);
        void remove(const QString& sessionId);

    private:
        DocumentSceneContext* ensureContext(const QString& sessionId);
        void releaseContext(const QString& sessionId, quint64 generation);

        std::unordered_map<QString, std::unique_ptr<DocumentSceneContext>> m_contexts;
        const IDocumentIdentitySource* m_identity = nullptr;
        DocumentSharedServices m_shared;
        SceneEditService* m_fillGeometryEdit = nullptr;
        DocumentLifecycleHost m_lifecycle;
        std::unordered_map<QString, bool> m_reportedDirty;
        quint64 m_nextGeneration = 1;
        bool m_shuttingDown = false;
        bool m_shutdownNotified = false;
    };
} // namespace CadUi

