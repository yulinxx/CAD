#include "Services/CadServices.h"

#include "Services/CommandExecutor.h"
#include "MultiDoc/MultiDocService.h"
#include "Services/LayerService.h"
#include "Services/SelectionEvents.h"
#include "Composition/ApplicationCompositionRoot.h"
#include "UiShell/Contract/IShellHost.h"

#include "Engine/Scene/SceneChangeSet.h"
#include "Engine2D/Core/SceneManager.h"
#include "Hardware/DeviceHost.h"
#include "Hardware/ProcessingJobService.h"
#include "Hardware/ToolpathJobSpec.h"
#include "UiCad/Laser.h"
#include "Services/LaserJobDocumentBinding.h"
#include "UiCad/Ports/ApplyingAlgorithmService.h"
#include "../ports/DrawnEntity2DResultApplier.h"
#include "Algorithms/TestGenerate/TestGenerateAlgorithmSlice.h"
#include "Algorithms/Boolean/BooleanAlgorithmSlice.h"
#include "Algorithms/Offset/OffsetAlgorithmSlice.h"
#include "Algorithms/Fill/FillAlgorithmSlice.h"
#include "Algorithms/Array/ArrayAlgorithmSlice.h"
#include "Algorithms/Fill/FillResultApplier.h"
#include "Algorithms/Nesting/NestingAlgorithmSlice.h"
#include "Algorithms/Nesting3D/NestingFromMeshAlgorithmSlice3D.h"
#if BUILD_UI3D
#include "UI3D/Operation/AlgorithmOperations3DHook.h"
#endif
#include "UiCad/CommandIds.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QMainWindow>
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
    out.workbenchId = imported.usedWorkbenchId;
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

    // 注入 MultiDocService；startJob 据 request.documentId 解析场景/图层。
    void bindMultiDocService(MultiDocService& multiDoc)
    {
        m_multiDoc = &multiDoc;
    }

    void setEmergencyStop(std::function<void()> callback)
    {
        m_emergencyStop = std::move(callback);
    }

    bool isAvailable() const override
    {
        return m_root.processingJobService() != nullptr;
    }

    // 新签名：客户只给 documentId + spec；场景/图层由 UiCad 内部解析。
    bool startJob(const LaserJobRequest& request, QString& error) override
    {
        DocumentSceneContext* ctx = m_multiDoc ? m_multiDoc->resolveContext(request.documentId) : nullptr;
        if (!ctx || !ctx->scene2D)
        {
            error = QStringLiteral("document not found");
            return false;
        }
        ProcessingJobService* job = m_root.processingJobService();
        if (!job)
        {
            error = QStringLiteral("Processing service is unavailable.");
            return false;
        }
        return job->startJob(*ctx->scene2D, ctx->layerManager2D.get(),
                             toToolpathSpec(request.spec), error);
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
    MultiDocService* m_multiDoc = nullptr;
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
        // 4g 批 0：无文档上下文的单文档路径回退根场景 applier/修订号。
        if (SceneEditService* rootEdit = root.sceneEditService())
        {
            m_rootApplier = std::make_unique<CadPorts::DrawnEntity2DResultApplier>(rootEdit);
            m_rootArrayApplier = std::make_unique<CadUi::ArrayResultApplier>(rootEdit);
        }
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
    // 4g 批 0：按 documentId 解析 applier/修订号；无文档上下文时回退根场景。
    void installDocumentResolvers(MultiDocService& multiDoc, ApplicationCompositionRoot& root)
    {
        m_service->setDocumentApplierResolver(
            [this, &multiDoc](const QString& documentId, const QString& algorithmId) -> AA::IResultApplier* {
                // 阵列有独立的逐文档 applier（阵列 + 群组一条撤销）。
                if (algorithmId == CadUi::kArrayAlgorithmId)
                {
                    return documentId.isEmpty()
                        ? m_rootArrayApplier.get()
                        : multiDoc.documentArrayApplier2D(documentId);
                }
                // 只有纯值批次写入类算法（实体批次 payload）才走 2D 实体 applier；
                // 其余算法（如套料）自行处理落库，不能被误接。
                const bool pureValueWrite = algorithmId == CadUi::kTestGenerateAlgorithmId
                    || algorithmId == CadUi::kBooleanAlgorithmId
                    || algorithmId == CadUi::kOffsetAlgorithmId
                    || algorithmId == CadUi::kFillAlgorithmId
                    || algorithmId == CadUi::kFillColorAlgorithmId;
                if (!pureValueWrite)
                    return nullptr;
                if (!documentId.isEmpty())
                {
                    if (AA::IResultApplier* docApplier = multiDoc.documentApplier2D(documentId))
                        return docApplier;
                }
                return m_rootApplier.get();
            });
        // 文档忙标记：任务期间阻止文档延迟释放（关闭等待算法收尾）。
        m_service->setDocumentTaskTracker(
            [&multiDoc](const QString& documentId) {
                return multiDoc.beginDocumentAlgorithmTask(documentId);
            },
            [&multiDoc](const QString& documentId) {
                multiDoc.endDocumentAlgorithmTask(documentId);
            });
        m_service->setDocumentRevisionResolver(
            [&multiDoc, &root](const QString& documentId, const QString& workbenchId) -> quint64 {
                if (!documentId.isEmpty())
                {
                    const quint64 revision = multiDoc.documentRevision(documentId);
                    if (revision != ~quint64(0))
                        return revision;
                }
                // 单文档客户无文档上下文：按工作台回退根场景（3D 算法在 3D 场景上做 Stale 校验）。
                if (workbenchId == QStringLiteral("3D"))
                {
                    if (Eg::SceneManager3D* scene3D = root.sceneManager3D())
                        return static_cast<quint64>(scene3D->currentRevision());
                }
                if (Eg::SceneManager* scene = root.sceneManager())
                    return static_cast<quint64>(scene->currentRevision());
                return ~quint64(0);
            });
    }
    CadPorts::ApplyingAlgorithmService* applyingService() const { return m_service.get(); }

private:
    std::unique_ptr<CadPorts::ApplyingAlgorithmService> m_service;
    std::unique_ptr<CadPorts::DrawnEntity2DResultApplier> m_rootApplier;
    std::unique_ptr<CadUi::ArrayResultApplier> m_rootArrayApplier;
    AA::AlgorithmCatalog m_catalog;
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
    , m_multiDoc(std::make_unique<MultiDocService>(root))
    , m_sceneTree2D(std::make_unique<SceneTreeSource2D>(root))
    , m_sceneTree3D(std::make_unique<SceneTreeSource3D>(m_defaultViewportFactory))
{
    // 加工作业与预览的 documentId → 场景解析需要 MultiDocService；
    // m_multiDoc 已由初始化列表创建，此处注入给 laserJobs 域与预览编译路径。
    // 4g 批 0：算法宿主同样按 documentId 解析 applier/修订号（单文档客户回退根场景）。
    if (m_multiDoc)
    {
        m_laserJobs->bindMultiDocService(*m_multiDoc);
        bindMultiDocService(*m_multiDoc);
        m_multiDoc->setAlgorithmHost(m_algorithms.get());
        m_algorithms->installDocumentResolvers(*m_multiDoc, root);
        // 根级操作绑定（单文档客户）同样经算法宿主提交。
        m_root.setAlgorithmHost(m_algorithms.get());
    }
    // 4g 批 1/2：测试图形生成与布尔运算迁入新算法服务（纯计算 + 按文档 applier 落库）。
    CadUi::attachTestGenerateAlgorithm(*this);
    CadUi::attachBooleanAlgorithm(*this);
    CadUi::attachOffsetAlgorithm(*this);
    CadUi::attachFillAlgorithm(*this);
#ifdef ENABLE_NESTING
    CadUi::attachNestingAlgorithm(*this);
    CadUi::attachNestingFromMeshAlgorithm(*this);
#if BUILD_UI3D
    // 3D 工作台的算法操作入口（UI 自有总线）经此钩子交回本服务提交，
    // 避免 UI 依赖 UiCad，同时保留 April 的 MainWindow3D 路径。
    AlgorithmOperations3DHook::setNestingFromMeshSubmitHook(
        [this, &root](OperationContext3D& ctx, const OperationRequest3D&, OperationResult3D& result) {
            return CadUi::submitNestingFromMesh(ctx, *m_algorithms, root.mainWindow(), QString(), result);
        });
#endif
#endif
    // 填充落库：按 documentId 解析目标文档服务，空 id 回退根场景（单文档客户）。
    m_fillApplier = std::make_unique<CadUi::FillResultApplier>(
        [multiDoc = m_multiDoc.get(), compositionRoot = &root](const QString& documentId,
            SceneEditService*& edit, LayerManager*& layers, LayerEditService*& layerEdit) {
            if (!documentId.isEmpty()
                && multiDoc->documentFillServices(documentId, edit, layers, layerEdit))
                return true;
            edit = compositionRoot->sceneEditService();
            layers = edit ? edit->layerManager() : nullptr;
            layerEdit = compositionRoot->layerEditService();
            return edit != nullptr;
        });
    m_algorithms->applyingService()->setResultApplier(CadUi::kFillAlgorithmId, m_fillApplier.get());
    m_algorithms->applyingService()->setResultApplier(CadUi::kFillColorAlgorithmId, m_fillApplier.get());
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
    m_files.setDispatchCallback([this, &root](const QString& commandId, QWidget* parent) {
        if (!CadUi::isImportCommand(commandId))
            return false;
        const CadUi::ImportCommandSpec* spec = CadUi::findImportCommandSpec(commandId);
        if (!spec)
            return false;
        // 父窗口由调用方/宿主注入（S9 §2.5）：调用方未给时回退组合根主窗口，
        // 对话框不得无主漂浮（与 AprilX dialog.file.open 的 shell 回退语义一致）。
        const QString path = FileDialogService::getOpenFileName(
            parent ? parent : static_cast<QWidget*>(root.mainWindow()),
            QString::fromUtf8(spec->title), QString::fromUtf8(spec->filter));
        if (path.isEmpty())
            return true; // 用户取消也算已处理
        // 位图没有读取器：与拖放同一条判据分流到 ImageImporter（菜单选图不再报格式不支持）。
        if (ImportService::isImageExtension(QFileInfo(path).suffix().toLower()))
        {
            const CadUi::ImportResult imageResult = m_files.importImageAt(path, 0.0, 0.0);
            if (!imageResult.ok)
                qWarning().noquote() << "[FilesAdapter] Image import failed:" << imageResult.error;
            return true;
        }
        ImportService* svc = root.importService();
        if (!svc)
            return false;
        ImportOptions opts;
        opts.importAsNewDocument = false;
        opts.autoFit = true;
        ::ImportResult result = svc->importFile(path, opts);
        if (!result.success)
            qWarning().noquote() << "[FilesAdapter] Import failed:" << result.message;
        // 直连导入服务拿不到 FilesAdapter 的返回值，后处理（切换工作台/适配视图）在此补调。
        m_files.notifyImportFinished(toCadUiImportResult(result));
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
        result.workbenchId = QStringLiteral("2D");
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
#if BUILD_UI3D
    // 钩子持有本对象与组合根引用：析构前必须解除。
    AlgorithmOperations3DHook::setNestingFromMeshSubmitHook({});
#endif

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

ILaserJobService* CadServices::laserJobs()
{
    return m_laserJobs.get();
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
    return *m_multiDoc;
}

IActiveSceneAccess& CadServices::activeSceneAccess()
{
    // m_multiDoc 同时实现 IActiveSceneAccess；未 build() 时回退到默认空实现。
    return m_multiDoc ? static_cast<IActiveSceneAccess&>(*m_multiDoc) : Services::activeSceneAccess();
}

ISceneBinding& CadServices::sceneBinding()
{
    return *m_multiDoc;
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
