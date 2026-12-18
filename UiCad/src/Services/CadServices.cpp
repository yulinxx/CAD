#include "Services/CadServices.h"

#include "Services/CommandExecutor.h"
#include "Services/LayerService.h"
#include "Services/SelectionEvents.h"
#include "Composition/ApplicationCompositionRoot.h"
#include "UiShell/Contract/IShellHost.h"

#include "Engine/Scene/SceneChangeSet.h"
#include "Engine2D/Core/SceneManager.h"
#include "Hardware/DeviceHost.h"
#include "Hardware/ProcessingJobService.h"
#include "Hardware/ToolpathJobSpec.h"
#include "UiCad/Ports/LaserProcess.h"
#include "UiCad/Ports/ApplyingAlgorithmService.h"
#include "UiCad/CommandIds.h"

#include <QCoreApplication>
#include "Export/ExportDispatcher.h"
#include "Import/ImportContext.h"
#include "Import/ImportDispatcher.h"
#include "Import/ImportOptions.h"
#include "Import/ImportProgressRunner.h"
#include "Import/ImportService.h"
#include "UI/Dlg/IPropertyEditTarget.h"
#include "UI/Safety/EmergencyStopController.h"
#include "UI/Service/ViewCaptureService.h"
#include "UI/Services/FileDialogService.h"
#include "UI/Services/ViewportActionHub.h"
#include "../../UI/2D/Src/Adapter/ImageImporter.h"
#include "UI2D/Manager/UnitManager.h"
#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Service/EntityPropertyEditSession2D.h"
#include "Engine2D/Core/SceneNotifier.h"

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#include "UI3D/Edit/SceneEditService3D.h"
#include "UI3D/Operation/OperationBus3D.h"
#include "UI3D/Service/EntityPropertyEditSession3D.h"
#include "UI3D/Service/SceneMonitor3D.h"
#include "UI3D/Service/SelectionService3D.h"
#endif

#include <QList>
#include <QMetaObject>

#include <utility>
#include <vector>

namespace CadUi
{
namespace
{
std::vector<Eg::EntityId> toEntityIds(const QStringList& ids)
{
    std::vector<Eg::EntityId> entityIds;
    entityIds.reserve(static_cast<std::size_t>(ids.size()));
    for (const QString& id : ids)
    {
        bool ok = false;
        const qlonglong value = id.toLongLong(&ok);
        if (ok)
            entityIds.push_back(static_cast<Eg::EntityId>(value));
    }
    return entityIds;
}

CadUi::ImportResult toCadUiImportResult(const ::ImportResult& imported)
{
    CadUi::ImportResult out;
    out.ok = imported.success;
    out.documentsCreated = imported.entityCount;
    out.error = imported.message;
    return out;
}

ToolpathJobSpec toToolpathSpec(const LaserJobSpec& spec)
{
    ToolpathJobSpec out;
    out.jobId = spec.jobId;
    out.defaultParams.powerPercent = spec.powerPercent;
    out.defaultParams.speedMmPerSec = spec.speedMmPerSec;
    out.defaultParams.passes = spec.passes;
    out.defaultParams.focusOffsetMm = spec.focusOffsetMm;
    return out;
}

// 订阅句柄：持有一组 Qt 连接，析构即断开（D1 统一 RAII 订阅语义）。
template <typename SubscriptionInterface>
class ConnectionSubscription final : public SubscriptionInterface
{
public:
    explicit ConnectionSubscription(QList<QMetaObject::Connection> connections)
        : m_connections(std::move(connections))
    {
    }

    ~ConnectionSubscription() override
    {
        for (const QMetaObject::Connection& connection : m_connections)
        {
            if (connection)
                QObject::disconnect(connection);
        }
    }

private:
    QList<QMetaObject::Connection> m_connections;
};

using HistorySubscription = ConnectionSubscription<IEditHistorySubscription>;
using SafetySubscription = ConnectionSubscription<ISafetySubscription>;
} // namespace

// 属性目标：2D/3D 分支在 UiCad 内下沉；每次按 id 重新解析图元，不缓存可能过期的编辑会话。
class CadServices::PropertyTarget final : public IPropertyTarget
{
public:
    PropertyTarget(ApplicationCompositionRoot& root,
                   CadPorts::DefaultViewportFactory& factory,
                   std::function<bool()> isThreeD)
        : m_root(root)
        , m_factory(factory)
        , m_isThreeD(std::move(isThreeD))
    {
    }

    PropertyModel buildPropertyModel(const QStringList& ids) const override
    {
#if BUILD_UI3D
        if (isThreeD())
        {
            const auto& services = m_factory.services3D();
            if (Eg::SceneManager3D* scene = services.sceneManager())
            {
                const EntityPropertyEditSession3D session(scene, toEntityIds(ids), services.sceneEditService());
                return session.buildModel();
            }
        }
#endif
        SceneEditService* edit = m_root.sceneEditService();
        const EntityPropertyEditSession2D session(edit, toEntityIds(ids));
        return session.buildModel();
    }

    void refresh() override
    {
        // 属性模型按需构建，没有内部缓存需要刷新；面板重新 build 即得到最新状态。
    }

    std::shared_ptr<IPropertyEditTarget> createEditTarget(const QStringList& ids) override
    {
#if BUILD_UI3D
        if (isThreeD())
        {
            const auto& services = m_factory.services3D();
            if (Eg::SceneManager3D* scene = services.sceneManager())
            {
                return std::make_shared<EntityPropertyEditSession3D>(
                    scene, toEntityIds(ids), services.sceneEditService());
            }
        }
#endif
        SceneEditService* edit = m_root.sceneEditService();
        if (!edit || ids.isEmpty())
            return {};
        return std::make_shared<EntityPropertyEditSession2D>(edit, toEntityIds(ids));
    }

private:
    bool isThreeD() const
    {
        return m_isThreeD && m_isThreeD();
    }

    ApplicationCompositionRoot& m_root;
    CadPorts::DefaultViewportFactory& m_factory;
    std::function<bool()> m_isThreeD;
};

// 当前文档的窄视图：场景变更流从组合根的 2D 场景读取并翻译成 UiCad 自有类型，
// 客户因此不需要包含 Engine/Scene/SceneChangeSet.h。
class CadServices::DocumentService final : public IDocumentService
{
public:
    DocumentService(ApplicationCompositionRoot& root, CadPorts::DefaultViewportFactory& factory)
        : m_root(root)
        , m_factory(factory)
        , m_stream(root.sceneManager())
    {
    }

    ~DocumentService() override
    {
        detachSceneObserver();
    }

    int currentDocumentId() const override
    {
        // 组合根本身只承载一个 2D 场景；多文档由客户层编号，这里用 0 表示“有文档”。
        return m_root.sceneManager() != nullptr ? 0 : -1;
    }

    QObject* changeNotifier() override
    {
        return m_root.operationBus();
    }

    IDocumentChangeStream* changeStream() override
    {
        return m_root.sceneManager() != nullptr ? &m_stream : nullptr;
    }

    std::unique_ptr<IDocumentSubscription> subscribeSceneChanged(std::function<void()> handler) override
    {
        if (!handler)
            return {};
        Eg::SceneManager* scene = m_root.sceneManager();
        if (!scene)
            return nullptr;

        const int id = m_nextId++;
        m_handlers.insert(id, std::move(handler));
        attachSceneObserverIfNeeded(scene);

        QMetaObject::Connection connection;
#if BUILD_UI3D
        // 3D 服务可能被 setSceneManager 整体重建：订阅时现取 monitor，连接以 monitor 为上下文。
        if (SceneMonitor3D* monitor = m_factory.services3D().sceneMonitor())
        {
            connection = QObject::connect(monitor, &SceneMonitor3D::sceneChanged, monitor,
                [this]() { notifySceneChanged(); });
        }
#endif
        return std::make_unique<Subscription>(this, id, connection);
    }

private:
    class ChangeStream final : public IDocumentChangeStream
    {
    public:
        explicit ChangeStream(Eg::ISceneChangeStream* stream)
            : m_stream(stream)
        {
        }

        Cursor currentRevision() const override
        {
            return m_stream ? m_stream->currentRevision() : 0;
        }

        bool readChanges(Cursor from, DocumentChangeSet& output) const override
        {
            if (!m_stream)
                return false;
            Eg::SceneChangeSet changes;
            if (!m_stream->readChanges(from, changes))
                return false;
            output.fromRevision = changes.fromRevision;
            output.toRevision = changes.toRevision;
            output.changes.clear();
            output.changes.reserve(changes.changes.size());
            for (const Eg::SceneChange& change : changes.changes)
            {
                output.changes.push_back(DocumentChange{
                    static_cast<std::int64_t>(change.entityId),
                    static_cast<DocumentChangeKind>(change.kinds),
                    change.revision});
            }
            return true;
        }

    private:
        Eg::ISceneChangeStream* m_stream = nullptr;
    };

    class SceneObserver final : public Eg::SceneNotifier::IObserver
    {
    public:
        explicit SceneObserver(DocumentService& owner)
            : m_owner(owner)
        {
        }

        int observerPriority() const override
        {
            return Eg::ObserverPriority::SceneTree;
        }

        void onSceneChanged() override
        {
            m_owner.notifySceneChanged();
        }

    private:
        DocumentService& m_owner;
    };

    class Subscription final : public IDocumentSubscription
    {
    public:
        Subscription(DocumentService* owner, int id, QMetaObject::Connection connection)
            : m_owner(owner)
            , m_id(id)
            , m_connection(connection)
        {
        }

        ~Subscription() override
        {
            if (m_connection)
                QObject::disconnect(m_connection);
            if (m_owner)
                m_owner->unsubscribe(m_id);
        }

    private:
        DocumentService* m_owner{ nullptr };
        int m_id{ 0 };
        QMetaObject::Connection m_connection;
    };

    void unsubscribe(int id)
    {
        m_handlers.remove(id);
        if (m_handlers.isEmpty())
            detachSceneObserver();
    }

    void notifySceneChanged()
    {
        const auto handlers = m_handlers.values();
        for (const auto& handler : handlers)
        {
            if (handler)
                handler();
        }
    }

    void attachSceneObserverIfNeeded(Eg::SceneManager* scene)
    {
        if (m_observer || !scene)
            return;
        m_observer = std::make_unique<SceneObserver>(*this);
        scene->addObserver(m_observer.get());
    }

    void detachSceneObserver()
    {
        if (!m_observer)
            return;
        if (Eg::SceneManager* scene = m_root.sceneManager())
            scene->removeObserver(m_observer.get());
        m_observer.reset();
    }

    ApplicationCompositionRoot& m_root;
    CadPorts::DefaultViewportFactory& m_factory;
    ChangeStream m_stream;
    QHash<int, std::function<void()>> m_handlers;
    int m_nextId{ 1 };
    std::unique_ptr<SceneObserver> m_observer;
};

// 加工作业域：把组合根的 ProcessingJobService 收成 UiCad 端口，
// 客户不再需要包含 Hardware 头或持有组合根。
class CadServices::LaserJobService final : public ILaserJobService
{
public:
    explicit LaserJobService(ApplicationCompositionRoot& root)
        : m_root(root)
    {
    }

    void setEmergencyStop(std::function<void()> callback)
    {
        m_emergencyStop = std::move(callback);
    }

    bool isAvailable() const override
    {
        return m_root.processingJobService() != nullptr;
    }

    bool startJob(const Eg::SceneManager& scene, const LayerManager* layers,
                  const LaserJobSpec& spec, QString& error) override
    {
        ProcessingJobService* job = m_root.processingJobService();
        if (!job)
        {
            error = QStringLiteral("Processing service is unavailable.");
            return false;
        }
        return job->startJob(scene, layers, toToolpathSpec(spec), error);
    }

    bool pauseJob(QString& error) override
    {
        ProcessingJobService* job = m_root.processingJobService();
        if (!job)
        {
            error = QStringLiteral("Processing service is unavailable.");
            return false;
        }
        return job->pauseJob(error);
    }

    bool resumeJob(QString& error) override
    {
        ProcessingJobService* job = m_root.processingJobService();
        if (!job)
        {
            error = QStringLiteral("Processing service is unavailable.");
            return false;
        }
        return job->resumeJob(error);
    }

    bool abortJob(QString& error) override
    {
        ProcessingJobService* job = m_root.processingJobService();
        if (!job)
        {
            error = QStringLiteral("Processing service is unavailable.");
            return false;
        }
        return job->abortJob(error);
    }

    bool isRunning() const override
    {
        ProcessingJobService* job = m_root.processingJobService();
        return job != nullptr && job->isRunning();
    }

    bool isPaused() const override
    {
        ProcessingJobService* job = m_root.processingJobService();
        return job != nullptr && job->isPaused();
    }

    void requestEmergencyStop() override
    {
        // 与 ISafetyService::triggerEmergencyStop() 共用同一入口（设备 → 作业 → 状态机）。
        if (m_emergencyStop)
            m_emergencyStop();
    }

private:
    ApplicationCompositionRoot& m_root;
    std::function<void()> m_emergencyStop;
};

class CadServices::AlgorithmHost final : public IAlgorithmHost
{
public:
    explicit AlgorithmHost(ApplicationCompositionRoot& root)
        : m_service(std::make_unique<CadPorts::ApplyingAlgorithmService>())
    {
        // 算法落库/修订上下文取自定义服务所在的组合根；回调守卫跟随应用对象。
        AA::ApplyContext applyContext;
        applyContext.workbenchId = QStringLiteral("2D");
        m_service->setApplyContext(applyContext);
        m_service->setCallbackGuard(QCoreApplication::instance());
        (void)root;
    }
    AA::IAlgorithmService& service() override { return *m_service; }
    AA::AlgorithmCatalog& catalog() override { return m_catalog; }
    bool registerCompute(const QString& algorithmId,
        std::function<AA::AlgorithmResult(const AA::AlgorithmRequest&)> compute) override
    {
        if (algorithmId.isEmpty() || !compute)
            return false;
        m_service->registerAlgorithm(algorithmId, [compute = std::move(compute)](
            const AA::AlgorithmRequest& request,
            const CadPorts::ApplyingAlgorithmService::ComputeContext&) { return compute(request); });
        return true;
    }
    bool registerContextCompute(const QString& algorithmId, AlgorithmContextCompute compute) override
    {
        if (algorithmId.isEmpty() || !compute)
            return false;
        m_service->registerAlgorithm(algorithmId, [compute = std::move(compute)](
            const AA::AlgorithmRequest& request,
            const CadPorts::ApplyingAlgorithmService::ComputeContext& context) {
                AlgorithmComputeContext adapted;
                adapted.cancelRequested = context.cancelRequested;
                adapted.reportProgress = context.reportProgress;
                return compute(request, adapted);
            });
        return true;
    }
    void setResultApplier(const QString& algorithmId, AA::IResultApplier* applier) override
    {
        if (algorithmId.isEmpty())
            m_service->setResultApplier(applier);
        else
            m_service->setResultApplier(algorithmId, applier);
    }
    void setDocumentRevisionSource(const QString& algorithmId, AA::IDocumentRevisionSource* source) override
    {
        if (algorithmId.isEmpty())
            m_service->setDocumentRevisionSource(source);
        else
            m_service->setDocumentRevisionSource(algorithmId, source);
    }
    void setCallbackGuard(QObject* guard) override { m_service->setCallbackGuard(guard); }
    CadPorts::ApplyingAlgorithmService* applyingService() const { return m_service.get(); }

private:
    std::unique_ptr<CadPorts::ApplyingAlgorithmService> m_service;
    AA::AlgorithmCatalog m_catalog;
};

class CadServices::MultiDocumentHost final : public IMultiDocumentHost
{
public:
    explicit MultiDocumentHost(ApplicationCompositionRoot& root) : m_root(root) {}
    QString createDocument() override { return {}; }
    bool closeDocument(const QString&) override { return false; }
    QStringList documentIds() const override { return {}; }
    QString activeDocumentId() const override { return {}; }
    bool activateDocument(const QString&) override { return false; }
    bool isThreeD(const QString&) const override { return false; }
    bool setThreeD(const QString&, bool) override { return false; }
    QWidget* createViewport(const QString&, QWidget*, const DocumentViewportCallbacks&) override { return nullptr; }
    void destroyViewport(const QString&, QWidget*) override {}
    CadPorts::ICadViewport* viewportForDocument(const QString&) const override { return nullptr; }
    void activateViewport(const QString&) override {}
    bool importFile(const QString&, const QString&, QString* error) override { if (error) *error = QStringLiteral("Not implemented."); return false; }
    void exportFile(const QString&, const DocumentExportRequest&, std::function<void(bool, const QString&)> completion) override { if (completion) completion(false, QStringLiteral("Not implemented.")); }
    CadCommandResult executeCommand(const QString&, const QString&, const QVariantMap&) override { return {}; }
    void setLifecycleCallbacks(DocumentLifecycleCallbacks) override {}
private:
    ApplicationCompositionRoot& m_root;
};

class CadServices::SceneBinding final : public ISceneBinding
{
public:
    explicit SceneBinding(ApplicationCompositionRoot& root) : m_root(root) {}
    void setChangeHandler(ChangeHandler) override {}
    void refresh() override {}
    QVariantList sceneItems(const QString&) const override { return {}; }
    QVariantList propertyItems(const QString&) const override { return {}; }
    int selectedCount(const QString&) const override { return 0; }
    QString selectionSummary(const QString&) const override { return {}; }
    bool select(const QString&, const QString&, bool) override { return false; }
    bool setVisible(const QString&, const QString&, bool) override { return false; }
    bool setLocked(const QString&, const QString&, bool) override { return false; }
    bool rename(const QString&, const QString&, const QString&) override { return false; }
    bool setProperty(const QString&, const QString&, const QVariant&) override { return false; }
private:
    ApplicationCompositionRoot& m_root;
};

CadServices::CadServices(ApplicationCompositionRoot& root)
    : m_root(root)
    , m_view(
          [&root](int) {
              if (Eg::SceneManager* scene = root.sceneManager())
                  scene->notifySceneChanged();
          },
          [&root](const ViewRequest& request) {
              if (ViewportActionHub* hub = root.viewportActionHub(); hub && !request.viewKind.isEmpty())
                  hub->handle(request.viewKind);
          })
    , m_documents(std::make_unique<DocumentService>(root, m_defaultViewportFactory))
    , m_laserJobs(std::make_unique<LaserJobService>(root))
    , m_history(
          [&root]() {
              IUndoRedoManager* undoRedo = root.undoRedoManager();
              return undoRedo != nullptr && undoRedo->canUndo();
          },
          [&root]() {
              IUndoRedoManager* undoRedo = root.undoRedoManager();
              return undoRedo != nullptr && undoRedo->canRedo();
          },
          [&root]() {
              if (IUndoRedoManager* undoRedo = root.undoRedoManager())
                  undoRedo->undo();
          },
          [&root]() {
              if (IUndoRedoManager* undoRedo = root.undoRedoManager())
                  undoRedo->redo();
          },
          [this](std::function<void()> handler) -> std::unique_ptr<IEditHistorySubscription> {
              if (!handler)
                  return {};
              QList<QMetaObject::Connection> connections;
              if (OperationBus* bus2D = m_root.operationBus())
              {
                  connections.append(QObject::connect(bus2D, &OperationBus::undoStateChanged, bus2D,
                      [handler]() { handler(); }));
                  connections.append(QObject::connect(bus2D, &OperationBus::operationCompleted, bus2D,
                      [handler](OperationId, bool success, const QString&) {
                          if (success)
                              handler();
                      }));
              }
#if BUILD_UI3D
              if (OperationBus3D* bus3D = m_defaultViewportFactory.services3D().operationBus())
              {
                  connections.append(QObject::connect(bus3D, &OperationBus3D::undoStateChanged, bus3D,
                      [handler]() { handler(); }));
                  connections.append(QObject::connect(bus3D, &OperationBus3D::operationCompleted, bus3D,
                      [handler](OperationId3D, bool success, const QString&) {
                          if (success)
                              handler();
                      }));
              }
#endif
              if (connections.isEmpty())
                  return nullptr;
              return std::make_unique<HistorySubscription>(std::move(connections));
          })
    , m_properties(std::make_unique<PropertyTarget>(
          root, m_defaultViewportFactory, [this]() { return m_view.isThreeD(); }))
    , m_safety(
          [&root]() {
              EmergencyStopController* emergencyStop = root.emergencyStopController();
              return emergencyStop != nullptr && emergencyStop->isReadOnly();
          },
          [this](bool readOnly) {
              // 只读态只能由急停状态机进入/退出：进入走同一急停入口，退出必须由用户
              // 物理复位并确认，不能由代码清除闭锁。
              if (!readOnly)
                  return;
              m_safety.triggerEmergencyStop();
          })
    , m_files([&root](const QStringList& fileList) {
          ImportResult result;
          ImportService* importService = root.importService();
          if (!importService)
              return result;

          ImportOptions options;
          options.importAsNewDocument = false;
          options.autoFit = true;

          QStringList errors;
          int succeeded = 0;
          for (const QString& file : fileList)
          {
              const ::ImportResult imported = importService->importFile(file, options);
              if (imported.success)
                  ++succeeded;
              else
                  errors.append(imported.message);
          }
          result.ok = !fileList.isEmpty() && succeeded == fileList.size();
          result.documentsCreated = succeeded;
          result.error = errors.join(QLatin1String("; "));
          return result;
      })
    , m_kit([&root]() { return root.isBuilt(); })
    , m_commandExecutor(std::make_unique<CommandExecutor>(root))
    , m_layers(std::make_unique<LayerService>(root))
    , m_selectionEvents(std::make_unique<SelectionEvents>())
    , m_algorithms(std::make_unique<AlgorithmHost>(root))
    , m_multiDocument(std::make_unique<MultiDocumentHost>(root))
    , m_sceneBinding(std::make_unique<SceneBinding>(root))
    , m_sceneTree2D(std::make_unique<SceneTreeSource2D>(root))
    , m_sceneTree3D(std::make_unique<SceneTreeSource3D>(m_defaultViewportFactory))
{
    // FilesAdapter 回调：扩展名/单文件导入/文件对话框命令/位图拖放导入。
    m_files.setExtensionsCallback([&root](const QString& workbenchId) {
        ImportService* svc = root.importService();
        return svc ? svc->importableExtensions(workbenchId) : QStringList{};
    });
    m_files.setImportOneCallback([&root](const QString& path, const FileImportOptions& options) -> CadUi::ImportResult {
        ImportService* svc = root.importService();
        if (!svc)
            return CadUi::ImportResult{};
        ImportOptions opts;
        opts.importAsNewDocument = options.importAsNewDocument;
        opts.autoFit = options.autoFit;
        return toCadUiImportResult(svc->importFile(path, opts));
    });
    m_files.setDispatchCallback([&root](const QString& commandId, QWidget* parent) {
        if (!CadUi::isImportCommand(commandId))
            return false;
        const CadUi::ImportCommandSpec* spec = CadUi::findImportCommandSpec(commandId);
        if (!spec)
            return false;
        const QString path = FileDialogService::getOpenFileName(
            parent, QString::fromUtf8(spec->title), QString::fromUtf8(spec->filter));
        if (path.isEmpty())
            return true; // 用户取消也算已处理
        ImportService* svc = root.importService();
        if (!svc)
            return false;
        ImportOptions opts;
        opts.importAsNewDocument = false;
        opts.autoFit = true;
        ::ImportResult result = svc->importFile(path, opts);
        if (!result.success)
            qWarning().noquote() << "[FilesAdapter] Import failed:" << result.message;
        return true;
    });
    m_files.setIsImageExtensionCallback([&root](const QString& extension) {
        return ImportService::isImageExtension(extension);
    });
    // 位图拖放/导入经 ImageImporter 落地：插入位图并归入位图图层（单步可撤销）。
    // 拖放路径不弹模态框（showDialogs=false），失败由调用方 qWarning 记录。
    m_files.setImportImageCallback([&root](const QString& path, double worldX, double worldY) -> CadUi::ImportResult {
        CadUi::ImportResult result;
        Eg::SceneManager* scene = root.sceneManager();
        SceneEditService* edit = root.sceneEditService();
        if (!scene || !edit)
        {
            result.error = QStringLiteral("No active 2D scene");
            return result;
        }
        const bool ok = ImageImporter::importFromFile(
            path, scene, root.layerManager(), QPointF(worldX, worldY), nullptr, edit, false);
        result.ok = ok;
        if (!ok)
            result.error = QStringLiteral("Image import failed: %1").arg(path);
        return result;
    });
    m_files.setImportWithProgressCallback(
        [&root](const QString& path, const FileImportOptions& options, QWidget* parent) -> CadUi::ImportResult {
            ImportService* svc = root.importService();
            if (!svc)
                return CadUi::ImportResult{};
            ImportOptions opts;
            opts.importAsNewDocument = options.importAsNewDocument;
            opts.autoFit = options.autoFit;
            ImportContext context;
            context.sourcePath = path;
            return toCadUiImportResult(ImportProgressRunner::run(svc, context, opts, parent));
        });
    m_files.setPostImportCallbacks(
        [this](const QString& workbenchId) {
            if (m_importWorkbenchSwitch)
                m_importWorkbenchSwitch(workbenchId);
        },
        [this]() {
            if (m_importViewportFit)
                m_importViewportFit();
        });

    // SafetyAdapter 绑定急停状态机：状态查询直接转发，触发顺序固定为
    // 设备关光/停机 → 中止运行中作业 → 锁存界面状态机。
    m_safety.setAvailableCallback([&root]() { return root.emergencyStopController() != nullptr; });
    m_safety.setStateQuery([&root]() -> SafetyState {
        EmergencyStopController* controller = root.emergencyStopController();
        if (!controller)
            return SafetyState::Normal;
        switch (controller->state())
        {
        case EmergencyStopController::State::EmergencyStopped:
            return SafetyState::EmergencyStopped;
        case EmergencyStopController::State::ResetConfirmed:
            return SafetyState::ResetConfirmed;
        case EmergencyStopController::State::Normal:
            return SafetyState::Normal;
        }
        return SafetyState::Normal;
    });
    m_safety.setCanConfirmResetCallback([&root]() {
        EmergencyStopController* controller = root.emergencyStopController();
        return controller != nullptr && controller->canConfirmReset();
    });
    m_safety.setConfirmResetCallback([&root]() {
        EmergencyStopController* controller = root.emergencyStopController();
        return controller != nullptr && controller->confirmReset();
    });
    m_safety.setPhysicalResetObservedQuery([&root]() {
        EmergencyStopController* controller = root.emergencyStopController();
        return controller != nullptr && controller->isPhysicalResetObserved();
    });
    m_safety.setMonitoringAvailableQuery([&root]() {
        EmergencyStopController* controller = root.emergencyStopController();
        return controller != nullptr && controller->isMonitoringAvailable();
    });
    m_safety.setTriggerCallback([&root]() {
        if (DeviceHost* host = root.deviceHost())
            host->requestEmergencyStop();
        if (ProcessingJobService* job = root.processingJobService();
            job && (job->isRunning() || job->isPaused()))
        {
            QString ignored;
            job->abortJob(ignored);
        }
        if (EmergencyStopController* controller = root.emergencyStopController())
            controller->triggerEmergencyStop();
    });
    m_safety.setSubscribeCallback(
        [&root](std::function<void()> handler) -> std::unique_ptr<ISafetySubscription> {
            if (!handler)
                return {};
            EmergencyStopController* controller = root.emergencyStopController();
            if (!controller)
                return nullptr;
            QList<QMetaObject::Connection> connections;
            connections.append(QObject::connect(controller, &EmergencyStopController::stateChanged, controller,
                [handler](EmergencyStopController::State) { handler(); }));
            connections.append(QObject::connect(controller,
                &EmergencyStopController::physicalResetObservedChanged, controller,
                [handler](bool) { handler(); }));
            connections.append(QObject::connect(controller,
                &EmergencyStopController::monitoringAvailableChanged, controller,
                [handler](bool) { handler(); }));
            return std::make_unique<SafetySubscription>(std::move(connections));
        });
    // 加工作业急停与安全域共用同一实现（消除两份触发顺序）。
    m_laserJobs->setEmergencyStop([this]() { m_safety.triggerEmergencyStop(); });

    // SelectionEvents 订阅 2D SceneNotifier 的选择变化广播。
    if (m_selectionEvents)
        m_selectionEvents->attachToScene(m_root.sceneManager());

    // CommandExecutor 取视口工厂（3D 命令按调用现取 services3D）。
    if (m_commandExecutor)
        m_commandExecutor->setViewportFactory(&m_defaultViewportFactory);

    // ViewAdapter 接 DefaultViewportFactory 与组合根服务。
    m_view.setViewportFactory(&m_defaultViewportFactory);
    m_defaultViewportFactory.setSceneDocument2D(m_root.document2D());
    m_defaultViewportFactory.setOperationBus(m_root.operationBus());
    m_defaultViewportFactory.setSelectionService(m_root.selectionService());
    m_defaultViewportFactory.setLayerManager(m_root.layerManager());
    m_defaultViewportFactory.setLayerManagerBridge(m_root.layerManagerBridge());
    m_defaultViewportFactory.setViewportActionHub(m_root.viewportActionHub());
    m_defaultViewportFactory.setSceneManager3D(m_root.sceneManager3D());
    m_view.setWorkbenchIdProvider([this]() { return m_root.currentWorkbenchId(); });
    m_view.setAvailableQuery([&root]() {
        return root.document2D() != nullptr && root.operationBus() != nullptr;
    });
    m_view.setToggleQuery([this](const QString& toggle) {
        ViewportActionHub* hub = m_root.viewportActionHub();
        return hub ? hub->isEnabled(toggle) : false;
    });
    m_view.setActionHandler([this](const QString& action) {
        ViewportActionHub* hub = m_root.viewportActionHub();
        if (hub)
            hub->handle(action);
    });
}

CadServices::~CadServices() = default;

void CadServices::setShellHost(AA::IShellHost* shellHost)
{
    m_shellHost = shellHost;
}

IDocumentService& CadServices::documents()
{
    return *m_documents;
}

ISelectionService& CadServices::selection()
{
#if BUILD_UI3D
    if (m_view.isThreeD())
    {
        if (ISelectionService* selection3D = m_defaultViewportFactory.services3D().selectionService())
            return *selection3D;
    }
#endif
    ISelectionService* selection = m_root.selectionService();
    return selection != nullptr ? *selection : m_fallback.selection();
}

IPropertyTarget& CadServices::properties()
{
    return *m_properties;
}

IEditHistory& CadServices::history()
{
    return m_history;
}

IImportExport& CadServices::files()
{
    return m_files;
}

IViewService& CadServices::view()
{
    return m_view;
}

ISafetyService& CadServices::safety()
{
    return m_safety;
}

ILaserJobService& CadServices::laserJobs()
{
    return *m_laserJobs;
}

IKitFactory& CadServices::kit()
{
    return m_kit;
}

AA::ICommandCatalog& CadServices::commandCatalog()
{
    return m_fallback.commandCatalog();
}

AA::ICommandInvoker& CadServices::commandInvoker()
{
    return *this;
}

AA::ICommandState& CadServices::commandState()
{
    return m_fallback.commandState();
}

ICommandExecutor& CadServices::commandExecutor()
{
    return *m_commandExecutor;
}

ILayerService& CadServices::layers()
{
    return *m_layers;
}

ISelectionEvents& CadServices::selectionEvents()
{
    return *m_selectionEvents;
}

IAlgorithmHost& CadServices::algorithms()
{
    return *m_algorithms;
}

IMultiDocumentHost& CadServices::multiDocument()
{
    return *m_multiDocument;
}

ISceneBinding& CadServices::sceneBinding()
{
    return *m_sceneBinding;
}

ISceneTree2D& CadServices::sceneTree2D()
{
    return *m_sceneTree2D;
}

ISceneTreeEvents2D& CadServices::sceneTreeEvents2D()
{
    return *m_sceneTree2D;
}

ISceneTree3D& CadServices::sceneTree3D()
{
    return *m_sceneTree3D;
}

ISceneTreeEvents3D& CadServices::sceneTreeEvents3D()
{
    return *m_sceneTree3D;
}

void CadServices::invoke(const QString& commandId)
{
    if (m_shellHost != nullptr)
        m_shellHost->invoke(commandId);
}

void CadServices::invokeWithArgs(const QString& commandId, const QJsonObject& args)
{
    if (m_shellHost != nullptr)
        m_shellHost->invokeWithArgs(commandId, args);
    else
        invoke(commandId);
}

SceneDocument2D* CadServices::document2D()
{
    return m_root.document2D();
}

OperationBus* CadServices::operationBus2D()
{
    return m_root.operationBus();
}

ISelectionService* CadServices::selectionService()
{
    return m_root.selectionService();
}

Eg::SceneManager* CadServices::sceneManager2D()
{
    return m_root.sceneManager();
}

SceneEditService* CadServices::sceneEditService2D()
{
    return m_root.sceneEditService();
}

LayerManager* CadServices::layerManager()
{
    return m_root.layerManager();
}

LayerEditService* CadServices::layerEditService()
{
    return m_root.layerEditService();
}

QtLayerManagerBridge* CadServices::layerManagerBridge()
{
    return m_root.layerManagerBridge();
}

ViewportActionHub* CadServices::viewportActionHub()
{
    return m_root.viewportActionHub();
}

Eg::EntityClipboard* CadServices::clipboard2D()
{
    return m_root.clipboard();
}

ImportService* CadServices::importService()
{
    return m_root.importService();
}

void CadServices::setImportWorkbenchSwitchCallback(std::function<void(const QString& workbenchId)> callback)
{
    m_importWorkbenchSwitch = callback;
    if (auto* import = m_root.importService())
        import->setWorkbenchSwitchCallback(callback);
}

void CadServices::setImportViewportFitCallback(std::function<void()> callback)
{
    m_importViewportFit = callback;
    if (auto* import = m_root.importService())
        import->setViewportFitCallback(callback);
}

void CadServices::setWorkbenchIdProvider(std::function<QString()> provider)
{
    m_root.setWorkbenchIdProvider(std::move(provider));
}

EmergencyStopController* CadServices::emergencyStopController()
{
    return m_root.emergencyStopController();
}

Eg::SceneManager3D* CadServices::sceneManager3D()
{
    return m_root.sceneManager3D();
}

UnitManager* CadServices::unitManager()
{
    return m_root.unitManager();
}

Ui::ViewCaptureService* CadServices::captureService()
{
    return m_root.captureService();
}

ImportDispatcher* CadServices::importDispatcher()
{
    return m_root.importDispatcher();
}

ExportDispatcher* CadServices::exportDispatcher()
{
    return m_root.exportDispatcher();
}
} // namespace CadUi
