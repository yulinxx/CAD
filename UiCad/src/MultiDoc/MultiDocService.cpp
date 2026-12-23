#include "MultiDocService.h"

#include "../ports/DrawnEntity2DResultApplier.h"
#include "../Algorithms/Array/ArrayAlgorithmSlice.h"

#include "Composition/ApplicationCompositionRoot.h"
#include "DocumentOperationBindings.h"
#include "UI/Services/SelectionService.h"
#include "UI/Services/ViewportActionHub.h"
#include "CadCommandExecution.h"
#include "UI2D/Operation/OperationBus.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/SceneNotifier.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Import/ImportDispatcher.h"
#include "Import/ImportOptions.h"
#include "Import/ImportResult.h"
#include "Import/ImportService.h"
#include "UiCad/Kit/Properties.h"
#include "UiCad/Kit/SceneTree.h"
#include "UiCad/Services.h"
#include "../../ports/DefaultViewportFactory.h"
#include "../../UI/2D/Src/Adapter/ImageImporter.h"
#include "UI2D/Service/EntityPropertyEditSession2D.h"
#include "UI2D/Service/EntityPropertyModel2D.h"
#include "UI/Documents/SceneTreeBuilder2D.h"
#include "UI/Documents/SceneTreeBuilder3D.h"

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#include "Engine3D/Selection/SelectionManager3D.h"
#include "UI3D/Edit/SceneEditService3D.h"
#include "UI3D/Service/EntityPropertyEditSession3D.h"
#include "UI3D/Service/SceneMonitor3D.h"
#include "UI3D/Operation/OperationBus3D.h"
#include "../../ports/Viewport3DServices.h"
#endif

#include <QMainWindow>
#include <QWidget>

#include <algorithm>
#include <unordered_set>

namespace CadUi
{
namespace
{
std::unordered_set<MultiDocService*>& s_instances()
{
    static std::unordered_set<MultiDocService*> instances;
    return instances;
}
} // namespace


namespace
{
QString displayNameForRow(const SceneTreeRowMeta2D& meta)
{
    if (!meta.displayName.isEmpty())
        return meta.displayName;
    return meta.typeName;
}

QVariantMap propertyToMap(const PropertyItem& item)
{
    QVariantMap m;
    m.insert(QStringLiteral("category"), item.category);
    m.insert(QStringLiteral("name"), item.name);
    m.insert(QStringLiteral("value"), item.value);
    m.insert(QStringLiteral("tooltip"), item.tooltip);
    m.insert(QStringLiteral("editable"), item.editable);
    switch (item.editType)
    {
    case PropertyEditType::Text: m.insert(QStringLiteral("type"), QStringLiteral("text")); break;
    case PropertyEditType::Number: m.insert(QStringLiteral("type"), QStringLiteral("number")); break;
    case PropertyEditType::Integer: m.insert(QStringLiteral("type"), QStringLiteral("integer")); break;
    case PropertyEditType::CheckBox: m.insert(QStringLiteral("type"), QStringLiteral("bool")); break;
    case PropertyEditType::Color: m.insert(QStringLiteral("type"), QStringLiteral("color")); break;
    default: m.insert(QStringLiteral("type"), QStringLiteral("readonly")); break;
    }
    return m;
}

std::vector<EntityId> parseIds(const QString& id)
{
    std::vector<EntityId> out;
    bool ok = false;
    const qlonglong v = id.toLongLong(&ok);
    if (ok)
        out.push_back(static_cast<EntityId>(v));
    return out;
}

void collectSelectedId2D(const char* id, void* context)
{
    auto* ids = static_cast<std::vector<EntityId>*>(context);
    if (!id)
        return;
    auto parsed = parseEntityId(std::string(id));
    if (parsed)
        ids->push_back(*parsed);
}
} // namespace

class MultiDocService::IdentitySource final : public IDocumentIdentitySource
{
public:
    explicit IdentitySource(MultiDocService& owner) : m_owner(owner) {}
    QString activeDocumentId() const override { return m_owner.m_activeDocumentId; }
    bool containsDocument(const QString& documentId) const override
    {
        return m_owner.m_documentIds.contains(documentId);
    }
    bool isThreeD(const QString& documentId) const override { return m_owner.m_threeDById.value(documentId, false); }

private:
    MultiDocService& m_owner;
};

struct MultiDocService::SceneObserver2D final : public Eg::SceneNotifier::IObserver
{
    MultiDocService* owner = nullptr;
    QString documentId;
    SceneObserver2D(MultiDocService* o, QString id) : owner(o), documentId(std::move(id)) {}
    int observerPriority() const override { return Eg::ObserverPriority::SceneTree; }
    void onSceneChanged() override { if (owner && owner->m_activeDocumentId == documentId) owner->notifyChanged(); }
    void onSelectionChanged() override { if (owner && owner->m_activeDocumentId == documentId) owner->notifyChanged(); }
    void onEntityAdded(Eg::AprEntity*) override { if (owner && owner->m_activeDocumentId == documentId) owner->notifyChanged(); }
    void onEntityRemoved() override { if (owner && owner->m_activeDocumentId == documentId) owner->notifyChanged(); }
    void onEntityReplaced(Eg::AprEntity*, Eg::AprEntity*) override { if (owner && owner->m_activeDocumentId == documentId) owner->notifyChanged(); }
};

struct MultiDocService::SceneObserver3D
{
    // 3D 观察暂不需要；占位以保持头文件一致。
};

MultiDocService::MultiDocService(ApplicationCompositionRoot& root)
    : m_root(root)
    , m_identity(std::make_unique<IdentitySource>(*this))
{
    s_instances().insert(this);
    m_store.setIdentitySource(m_identity.get());
    m_store.contextCreated = [this](const QString& id) {
        bindObservers(id);
        if (m_lifecycleCallbacks.contextCreated)
            m_lifecycleCallbacks.contextCreated(id);
        notifyChanged();
    };
    m_store.context3DReady = [this](const QString& id) {
        if (m_lifecycleCallbacks.context3DReady)
            m_lifecycleCallbacks.context3DReady(id);
        notifyChanged();
    };
    m_store.contextReleasing = [this](const QString& id) {
        unbindObservers(id);
        if (m_lifecycleCallbacks.contextReleasing)
            m_lifecycleCallbacks.contextReleasing(id);
        notifyChanged();
    };
    m_store.documentDirtyChanged = [this](const QString& id, bool dirty) {
        if (m_lifecycleCallbacks.documentDirtyChanged)
            m_lifecycleCallbacks.documentDirtyChanged(id, dirty);
        notifyChanged();
    };
    m_store.shutdownCompleted = [this]() {
        if (m_lifecycleCallbacks.shutdownCompleted)
            m_lifecycleCallbacks.shutdownCompleted();
    };
}

MultiDocService* MultiDocService::from(IMultiDocumentHost& host)
{
    auto* p = static_cast<MultiDocService*>(&host);
    return s_instances().count(p) ? p : nullptr;
}

const MultiDocService* MultiDocService::from(const IMultiDocumentHost& host)
{
    auto* p = static_cast<const MultiDocService*>(&host);
    return s_instances().count(const_cast<MultiDocService*>(p)) ? p : nullptr;
}

MultiDocService::~MultiDocService()
{
    s_instances().erase(this);
    // 先断观察回调，再释放视口与场景上下文。
    m_changeHandler = {};
    m_lifecycleCallbacks = {};
    for (auto it = m_sceneObservers2D.begin(); it != m_sceneObservers2D.end(); )
    {
        if (DocumentSceneContext* ctx = m_store.find(it->first))
            if (ctx->scene2D && it->second)
                ctx->scene2D->removeObserver(it->second.get());
        it = m_sceneObservers2D.erase(it);
    }
    m_viewports.clear();
    m_store.beginShutdown();
    // Store 的生命周期宿主会排队 release；这里显式清理残余上下文以保证析构期安全。
    for (const QString& id : m_documentIds)
        m_store.remove(id);
}

void MultiDocService::ensureSharedServices()
{
    if (m_sharedReady)
        return;
    // 组合层可能已先写入 activateTool/createOperationBindings 等共享回调；
    // 这里只补默认值，避免首次创建视口时把组合层接线覆盖成空实现。
    DocumentSharedServices shared = m_store.sharedServices();
    if (!shared.clipboard)
        shared.clipboard = m_root.clipboard();
    if (!shared.viewportActionHub)
        shared.viewportActionHub = m_root.viewportActionHub();
    if (!shared.unitManager)
        shared.unitManager = m_root.unitManager();
    if (!shared.captureService)
        shared.captureService = m_root.captureService();
    if (!shared.parentWidget)
        shared.parentWidget = static_cast<QWidget*>(m_root.mainWindow());
    if (!shared.importDispatcher)
        shared.importDispatcher = m_root.importDispatcher();
    if (!shared.exportDispatcher)
        shared.exportDispatcher = m_root.exportDispatcher();
    if (!shared.createOperationBindings)
    {
        shared.createOperationBindings = [this](DocumentSceneContext& context) {
            return createDocumentOperationBindings(context, m_store.sharedServices(), m_store);
        };
    }
    // 工具切换默认实现：落到本服务持有的文档视口（组合层无需再注入）。
    if (!shared.activateTool)
    {
        shared.activateTool = [this](const QString& documentId, const QString& toolName) {
            CadPorts::ICadViewport* viewport = viewportForDocument(documentId);
            return viewport && viewport->setActiveTool(toolName);
        };
    }
    m_store.setSharedServices(shared);
    m_sharedReady = true;
}

void MultiDocService::notifyChanged()
{
    if (m_changeHandler)
        m_changeHandler();
}

void MultiDocService::bindObservers(const QString& documentId)
{
    if (m_sceneObservers2D.count(documentId))
        return;
    DocumentSceneContext* ctx = m_store.find(documentId);
    if (!ctx || !ctx->scene2D)
        return;
    auto obs = std::make_unique<SceneObserver2D>(this, documentId);
    ctx->scene2D->addObserver(obs.get());
    m_sceneObservers2D.emplace(documentId, std::move(obs));
}

void MultiDocService::unbindObservers(const QString& documentId)
{
    auto it = m_sceneObservers2D.find(documentId);
    if (it != m_sceneObservers2D.end())
    {
        if (DocumentSceneContext* ctx = m_store.find(documentId))
            if (ctx->scene2D)
                ctx->scene2D->removeObserver(it->second.get());
        m_sceneObservers2D.erase(it);
    }
}

QString MultiDocService::createDocument()
{
    ensureSharedServices();
    const QString id = QStringLiteral("doc-%1").arg(m_nextId++);
    m_documentIds.push_back(id);
    m_threeDById.insert(id, false);
    if (m_activeDocumentId.isEmpty())
        m_activeDocumentId = id;
    // ensure2D() 会同步触发 store.contextCreated 回调（bindObservers + lifecycle + notifyChanged）。
    m_store.ensure2D(id);
    return id;
}

bool MultiDocService::closeDocument(const QString& documentId)
{
    if (!m_documentIds.contains(documentId))
        return false;
    destroyViewport(documentId, nullptr);
    // 只请求关闭：延迟释放由 DocumentLifecycle/Store 闸门负责（算法任务或视口拆除未完成时不得立即销毁上下文）。
    m_store.closeDocument(documentId);
    m_documentIds.removeAll(documentId);
    m_threeDById.remove(documentId);
    if (m_activeDocumentId == documentId)
        m_activeDocumentId = m_documentIds.isEmpty() ? QString() : m_documentIds.back();
    notifyChanged();
    return true;
}

QStringList MultiDocService::documentIds() const
{
    return m_documentIds;
}

QString MultiDocService::activeDocumentId() const
{
    return m_activeDocumentId;
}

bool MultiDocService::activateDocument(const QString& documentId)
{
    if (!m_documentIds.contains(documentId))
        return false;
    if (m_activeDocumentId == documentId)
        return true;
    m_activeDocumentId = documentId;
    m_store.rebindActiveFillGeometry();
    if (m_lifecycleCallbacks.activeChanged)
        m_lifecycleCallbacks.activeChanged(documentId);
    notifyChanged();
    return true;
}

bool MultiDocService::isThreeD(const QString& documentId) const
{
    // 身份源（AprilX DocumentManager）是实时真源；m_threeDById 仅作为同步缓存，
    // documentCreated/documentChanged 时可能尚未经 activeChanged 刷新。
    return m_store.isThreeD(documentId);
}

bool MultiDocService::setThreeD(const QString& documentId, bool threeD)
{
    if (!m_documentIds.contains(documentId))
        return false;
    m_threeDById.insert(documentId, threeD);
    ensureSharedServices();
    if (threeD)
        m_store.ensure3D(documentId);
    else
        m_store.ensure2D(documentId);
    if (m_activeDocumentId == documentId)
        m_store.rebindActiveFillGeometry();
    notifyChanged();
    return true;
}

QWidget* MultiDocService::createViewport(const QString& documentId, QWidget* parent,
                                         const DocumentViewportCallbacks& callbacks)
{
    ensureSharedServices();
    // 按维度解析/创建上下文（ensure 语义）：文档首次打开视口时上下文可能尚不存在，
    // 只查不建会让视图降级为占位面（S3 ② 回归）。
    const bool want3D = isThreeD(documentId);
#if BUILD_UI3D
    DocumentSceneContext* ctx = resolveContext(documentId, want3D);
#else
    DocumentSceneContext* ctx = resolveContext(documentId, false);
    (void)want3D;
#endif
    if (!ctx)
        return new QWidget(parent);

    // 同一文档重复创建视口时先清理旧条目，避免遗留旧 viewport/widget。
    if (const auto old = m_viewports.find(documentId); old != m_viewports.end())
    {
        QWidget* oldWidget = old->second->widget;
        destroyViewport(documentId, oldWidget);
    }

    auto entry = std::make_unique<ViewportEntry>();
    entry->factory = std::make_unique<CadPorts::DefaultViewportFactory>();
    std::unique_ptr<CadPorts::ICadViewport> viewport;

#if BUILD_UI3D
    if (want3D)
    {
        entry->factory->setServices3D(ctx->services3D.get());
        viewport = entry->factory->create3D(parent);
    }
    else
#endif
    {
        entry->factory->setSceneDocument2D(ctx->document2D.get());
        entry->factory->setOperationBus(ctx->operationBus2D.get());
        entry->factory->setSelectionService(ctx->selectionService2D.get());
        entry->factory->setLayerManager(ctx->layerManager2D.get());
        entry->factory->setLayerManagerBridge(ctx->layerBridge2D.get());
        entry->factory->setViewportActionHub(m_root.viewportActionHub());
        viewport = entry->factory->create2D(parent);
    }
    (void)want3D;

    if (!viewport || !viewport->widget())
        return new QWidget(parent);

    QWidget* widget = viewport->widget();
    widget->setObjectName(QStringLiteral("cad.viewport.%1").arg(documentId));
    if (callbacks.onCursor2D)
        viewport->setPositionCallback(callbacks.onCursor2D);
    if (callbacks.onCursor3D)
        viewport->setPosition3DCallback(callbacks.onCursor3D);
    if (callbacks.onActiveToolChanged)
        viewport->setActiveToolCallback(callbacks.onActiveToolChanged);

    entry->widget = widget;
    entry->viewport = std::move(viewport);
    m_store.setViewportAttached(documentId, true);
    CadPorts::ICadViewport* attached = entry->viewport.get();
    m_viewports[documentId] = std::move(entry);
    if (m_activeDocumentId == documentId)
        attached->makeActive();
    return widget;
}

void MultiDocService::destroyViewport(const QString& documentId, QWidget* viewport)
{
    const auto it = m_viewports.find(documentId);
    if (it != m_viewports.end())
    {
        it->second->viewport.reset();
        delete viewport;
        m_viewports.erase(it);
        m_store.markViewportDetached(documentId);
        return;
    }
    delete viewport;
    m_store.markViewportDetached(documentId);
}

CadPorts::ICadViewport* MultiDocService::viewportForDocument(const QString& documentId) const
{
    const auto it = m_viewports.find(documentId);
    return it == m_viewports.end() ? nullptr : it->second->viewport.get();
}

void MultiDocService::activateViewport(const QString& documentId)
{
    const auto it = m_viewports.find(documentId);
    if (it == m_viewports.end() || !it->second->viewport)
        return;
    if (m_root.viewportActionHub())
        m_root.viewportActionHub()->clearViewport();
    it->second->viewport->makeActive();
}

bool MultiDocService::importFile(const QString& documentId, const QString& path, QString* error)
{
    DocumentSceneContext* ctx = resolveContext(documentId);
    if (!ctx || !ctx->operationBindings2D)
    {
        if (error)
            *error = QStringLiteral("Document is not available.");
        return false;
    }
    return ctx->operationBindings2D->importFile(path, error);
}

bool MultiDocService::importFileGuarded(const QString& documentId, const QString& path, QString* error)
{
    return importFileGuarded(documentId, path, error, nullptr);
}

bool MultiDocService::importFileGuarded(const QString& documentId, const QString& path,
                                        QString* error, QString* workbenchId)
{
    DocumentSceneContext* ctx = resolveContext(documentId);
    if (!ctx || !ctx->operationBindings2D || !ctx->lifecycle
        || !ctx->lifecycle->beginSynchronousOperation())
    {
        if (error)
            *error = QStringLiteral("Document is not available or is closing.");
        if (workbenchId)
            workbenchId->clear();
        return false;
    }
    struct CloseGuard
    {
        DocumentLifecycle* lifecycle;
        ~CloseGuard() { lifecycle->endSynchronousOperation(); }
    } closeGuard{ctx->lifecycle};
    return ctx->operationBindings2D->importFileWithResult(path, error, workbenchId);
}

bool MultiDocService::importImageAtGuarded(const QString& documentId, const QString& path,
                                           double worldX, double worldY, QString* error)
{
    DocumentSceneContext* ctx = resolveContext(documentId);
    if (!ctx || !ctx->scene2D || !ctx->sceneEdit2D || !ctx->lifecycle
        || !ctx->lifecycle->beginSynchronousOperation())
    {
        if (error)
            *error = QStringLiteral("Document is not available or is closing.");
        return false;
    }
    struct CloseGuard
    {
        DocumentLifecycle* lifecycle;
        ~CloseGuard() { lifecycle->endSynchronousOperation(); }
    } closeGuard{ctx->lifecycle};
    if (m_store.isThreeD(ctx->documentId))
    {
        if (error)
            *error = QStringLiteral("Images can only be imported into 2D documents.");
        return false;
    }
    const bool ok = ImageImporter::importFromFile(path, ctx->scene2D.get(), ctx->layerManager2D.get(),
        QPointF(worldX, worldY), nullptr, ctx->sceneEdit2D.get(), false);
    if (!ok && error)
        *error = QStringLiteral("Image import failed: %1").arg(path);
    return ok;
}

bool MultiDocService::withActiveScene2D(const ActiveSceneOp& op, QString* error)
{
    DocumentSceneContext* ctx = m_store.activeContext();
    if (!ctx || !ctx->scene2D || !ctx->lifecycle
        || !ctx->lifecycle->beginSynchronousOperation())
    {
        if (error)
            *error = QStringLiteral("No active 2D scene is available or it is closing.");
        return false;
    }
    struct CloseGuard
    {
        DocumentLifecycle* lifecycle;
        ~CloseGuard() { lifecycle->endSynchronousOperation(); }
    } closeGuard{ctx->lifecycle};
    ActiveSceneHandle handle{ctx->scene2D.get(), ctx->layerManager2D.get()};
    return op(handle);
}

void MultiDocService::rebindActiveFillGeometry()
{
    m_store.rebindActiveFillGeometry();
}

void MultiDocService::unbindFillGeometry()
{
    m_store.unbindFillGeometry();
}

QString MultiDocService::closeBlockReason(const QString& documentId) const
{
    return m_store.lifecycleHost().closeBlockReason(documentId);
}

void MultiDocService::beginShutdown()
{
    m_store.beginShutdown();
}

quint64 MultiDocService::documentRevision2D(const QString& documentId) const
{
    if (documentId.isEmpty())
        return ~quint64(0);
    const DocumentSceneContext* ctx = resolveContext(documentId);
    return ctx && ctx->scene2D
        ? static_cast<quint64>(ctx->scene2D->currentRevision())
        : ~quint64(0);
}

quint64 MultiDocService::documentRevision(const QString& documentId) const
{
    if (documentId.isEmpty())
        return ~quint64(0);
    DocumentSceneContext* ctx = resolveContext(documentId);
    if (!ctx)
        return ~quint64(0);
    if (isThreeD(documentId) && ctx->scene3D)
        return static_cast<quint64>(ctx->scene3D->currentRevision());
    return ctx->scene2D ? static_cast<quint64>(ctx->scene2D->currentRevision()) : ~quint64(0);
}

bool MultiDocService::beginDocumentAlgorithmTask(const QString& documentId)
{
    return m_store.lifecycleHost().beginAlgorithmTask(documentId);
}

void MultiDocService::endDocumentAlgorithmTask(const QString& documentId)
{
    m_store.lifecycleHost().endAlgorithmTask(documentId);
}

AA::IResultApplier* MultiDocService::documentApplier2D(const QString& documentId) const
{
    DocumentSceneContext* ctx = resolveContext(documentId);
    return ctx ? ctx->entity2DApplier.get() : nullptr;
}

AA::IResultApplier* MultiDocService::documentArrayApplier2D(const QString& documentId) const
{
    DocumentSceneContext* ctx = resolveContext(documentId);
    return ctx ? ctx->arrayApplier.get() : nullptr;
}

bool MultiDocService::documentFillServices(const QString& documentId, SceneEditService*& edit,
    LayerManager*& layers, LayerEditService*& layerEdit) const
{
    DocumentSceneContext* ctx = resolveContext(documentId);
    if (!ctx)
        return false;
    edit = ctx->sceneEdit2D.get();
    layers = ctx->layerManager2D.get();
    layerEdit = ctx->layerEdit2D.get();
    return edit != nullptr;
}

void MultiDocService::setAlgorithmHost(IAlgorithmHost* host)
{
    m_store.setAlgorithmHost(host);
}

void MultiDocService::exportFile(const QString& documentId, const DocumentExportRequest& request,
                                 std::function<void(bool, const QString&)> completion)
{
    DocumentSceneContext* ctx = resolveContext(documentId);
    if (!ctx || !ctx->exportBinding)
    {
        if (completion)
            completion(false, QStringLiteral("Document is not available."));
        return;
    }
    DocumentExportRequestInternal internal;
    internal.filePath = request.filePath;
    internal.threeD = isThreeD(documentId) || request.format.compare(QStringLiteral("3d"), Qt::CaseInsensitive) == 0;
    internal.selectionOnly = false;
    internal.overwrite = true;
    ctx->exportBinding->exportFile(internal, std::move(completion));
}

CadCommandResult MultiDocService::executeCommand(const QString& documentId, const QString& commandId,
                                                 const QVariantMap& params)
{
    CadCommandResult result;
    const QString id = documentId.isEmpty() ? m_activeDocumentId : documentId;
    if (id.isEmpty() || !m_documentIds.contains(id) || m_store.isClosing(id))
    {
        result.state = CadCommandState::Failed;
        result.operationResult.message = QStringLiteral("Document is not available.");
        return result;
    }

    // 导出：走文档导出绑定（文件路径由调用方提供）。
    if (commandId == QStringLiteral("file.export"))
    {
        DocumentExportRequest req;
        req.filePath = params.value(QStringLiteral("filePath")).toString();
        req.format = isThreeD(id) ? QStringLiteral("3d") : QStringLiteral("2d");
        if (req.filePath.isEmpty())
        {
            result.state = CadCommandState::Failed;
            result.operationResult.message = QStringLiteral("Export path is empty.");
            return result;
        }
        bool ok = false;
        QString err;
        exportFile(id, req, [&](bool success, const QString& message) { ok = success; err = message; });
        result.mapped = true;
        result.state = ok ? CadCommandState::Succeeded : CadCommandState::Failed;
        result.operationResult.success = ok;
        result.operationResult.message = err;
        return result;
    }

    // 导入：仅支持显式 import 命令（文件路径由调用方给出时执行；否则交由上层处理）。
    if (commandId.startsWith(QLatin1String("file.import")))
    {
        const QString path = params.value(QStringLiteral("filePath")).toString();
        if (path.isEmpty())
        {
            result.state = CadCommandState::Unmapped;
            result.operationResult.message = QStringLiteral("Import path is empty.");
            return result;
        }
        QString err;
        const bool ok = importFile(id, path, &err);
        result.mapped = true;
        result.state = ok ? CadCommandState::Succeeded : CadCommandState::Failed;
        result.operationResult.success = ok;
        result.operationResult.message = err;
        return result;
    }

    const bool want3D = isThreeD(id) || params.value(QStringLiteral("kind")).toString() == QLatin1String("3D");
#if BUILD_UI3D
    if (want3D)
    {
        DocumentSceneContext* ctx3d = resolveContext(id, true);
        if (!ctx3d || !ctx3d->services3D || !ctx3d->services3D->operationBus())
        {
            result.state = CadCommandState::MissingBus;
            result.operationResult.message = QStringLiteral("3D context is not available.");
            return result;
        }
        // 通用 SEL 在 3D 中只退出变换 gizmo，不清除选择集；该操作没有独立菜单命令 ID。
        if (commandId == QLatin1String("tool.select")
            && ctx3d->services3D->operationBus()->hasOperation(OperationId3D::Edit_TransformNone))
        {
            const OperationResult3D r3 = ctx3d->services3D->operationBus()->run(
                OperationId3D::Edit_TransformNone, OperationSource3D::Menu);
            result.mapped = true;
            result.state = r3.success ? CadCommandState::Succeeded : CadCommandState::Failed;
            result.operationResult.success = r3.success;
            return result;
        }
        return CadPorts::executeSingle3D(commandId, ctx3d->services3D->operationBus(), params);
    }
#else
    if (want3D)
    {
        result.state = CadCommandState::Failed;
        result.operationResult.message = QStringLiteral("3D is not available.");
        return result;
    }
#endif

    DocumentSceneContext* ctx = resolveContext(id);
    if (!ctx || !ctx->operationBus2D)
    {
        result.state = CadCommandState::MissingBus;
        result.operationResult.message = QStringLiteral("2D operation bus is not available.");
        return result;
    }

    const QString toolName = CadPorts::toolNameForCommandId(commandId);
    const bool isToolCommand = !toolName.isEmpty();
    if (isToolCommand)
    {
        if (auto* vp = viewportForDocument(id))
        {
            if (vp->setActiveTool(toolName))
            {
                result.mapped = true;
                result.state = CadCommandState::Succeeded;
                result.operationResult.success = true;
                return result;
            }
        }
    }

    OperationBus* bus = ctx->operationBus2D.get();
    const QString routedCommandId = commandId == QLatin1String("view.fit_all")
        ? QStringLiteral("view.zoom_fit") : commandId;
    const CadCommandResult result2d = CadPorts::executeSingle2D(routedCommandId, bus, params,
        CadPorts::BareOperationPolicy::RequireHandler);
    if (isToolCommand)
    {
        CadCommandResult out = result2d;
        out.operationResult.success = result2d.handlerPresent && result2d.operationResult.success;
        if (out.operationResult.success)
            out.state = CadCommandState::Succeeded;
        return out;
    }
    if (result2d.route == CadCommandRoute::Menu || result2d.route == CadCommandRoute::Dialog)
    {
        CadCommandResult out = result2d;
        out.state = CadCommandState::Succeeded; // 已路由（菜单/对话框）即视为已处理
        out.operationResult.success = true;
        return out;
    }
    if (result2d.state == CadCommandState::Unmapped)
    {
        if (commandId.startsWith(QLatin1String("file.import")))
        {
            result.state = CadCommandState::Unmapped;
            result.operationResult.message = QStringLiteral("Import command requires file path.");
            return result;
        }
        return result2d;
    }
    return result2d;
}

void MultiDocService::setLifecycleCallbacks(DocumentLifecycleCallbacks callbacks)
{
    m_lifecycleCallbacks = std::move(callbacks);
}

void MultiDocService::bindIdentitySource(const IDocumentIdentitySource* identity)
{
    // 外部身份源优先；为空则退回内置 identity。
    m_store.setIdentitySource(identity ? identity : m_identity.get());
}

void MultiDocService::bindIdentityCallbacks(std::function<QString()> activeId,
                                            std::function<bool(const QString&)> contains,
                                            std::function<bool(const QString&)> isThreeD)
{
    class CallbackIdentitySource final : public IDocumentIdentitySource
    {
    public:
        CallbackIdentitySource(std::function<QString()> a,
                               std::function<bool(const QString&)> c,
                               std::function<bool(const QString&)> t)
            : m_active(std::move(a)), m_contains(std::move(c)), m_threeD(std::move(t)) {}
        QString activeDocumentId() const override { return m_active ? m_active() : QString(); }
        bool containsDocument(const QString& id) const override { return m_contains && m_contains(id); }
        bool isThreeD(const QString& id) const override { return m_threeD && m_threeD(id); }
    private:
        std::function<QString()> m_active;
        std::function<bool(const QString&)> m_contains;
        std::function<bool(const QString&)> m_threeD;
    };

    if (!activeId && !contains && !isThreeD)
    {
        m_externalIdentity.reset();
        m_store.setIdentitySource(m_identity.get());
        return;
    }
    m_externalIdentity = std::make_unique<CallbackIdentitySource>(
        std::move(activeId), std::move(contains), std::move(isThreeD));
    m_store.setIdentitySource(m_externalIdentity.get());
}

void MultiDocService::syncDocumentIds(const QStringList& ids)
{
    m_documentIds = ids;
    for (const QString& id : ids)
    {
        if (!m_threeDById.contains(id))
            m_threeDById.insert(id, false);
    }
    // 清理已不存在的缓存 id。
    for (auto it = m_threeDById.begin(); it != m_threeDById.end(); )
    {
        if (!m_documentIds.contains(it.key()))
            it = m_threeDById.erase(it);
        else
            ++it;
    }
    if (!m_documentIds.contains(m_activeDocumentId))
        m_activeDocumentId = m_documentIds.isEmpty() ? QString() : m_documentIds.back();
}

void MultiDocService::setActiveDocumentId(const QString& documentId)
{
    if (documentId.isEmpty() || !m_documentIds.contains(documentId))
        return;
    m_activeDocumentId = documentId;
}

void MultiDocService::setDocumentThreeD(const QString& documentId, bool threeD)
{
    if (documentId.isEmpty())
        return;
    if (!m_documentIds.contains(documentId))
        m_documentIds.push_back(documentId);
    m_threeDById.insert(documentId, threeD);
}

DocumentSceneContext* MultiDocService::resolveContext(const QString& documentId) const
{
    const QString id = documentId.isEmpty() ? m_activeDocumentId : documentId;
    if (id.isEmpty())
        return const_cast<DocumentSceneStore&>(m_store).activeContext();
    return const_cast<DocumentSceneStore&>(m_store).find(id);
}

DocumentSceneContext* MultiDocService::resolveContext(const QString& documentId, bool wantThreeD) const
{
    const QString id = documentId.isEmpty() ? m_activeDocumentId : documentId;
    if (id.isEmpty())
        return nullptr;
    if (wantThreeD)
        return const_cast<DocumentSceneStore&>(m_store).ensure3D(id);
    return const_cast<DocumentSceneStore&>(m_store).ensure2D(id);
}

void MultiDocService::setChangeHandler(ChangeHandler handler)
{
    m_changeHandler = std::move(handler);
}

void MultiDocService::refresh()
{
    if (!m_activeDocumentId.isEmpty())
        bindObservers(m_activeDocumentId);
    notifyChanged();
}

QVariantList MultiDocService::sceneItems(const QString& documentId) const
{
    QVariantList out;
    const DocumentSceneContext* ctx = resolveContext(documentId);
    const bool want3D = isThreeD(documentId.isEmpty() ? m_activeDocumentId : documentId);
    if (!ctx)
        return out;
    if (want3D)
    {
#if BUILD_UI3D
        if (!ctx->scene3D)
            return out;
        const auto model = SceneTreeBuilder3D::build(ctx->scene3D.get());
        for (const auto& node : model.nodes)
        {
            QVariantMap m;
            m.insert(QStringLiteral("id"), node.id);
            m.insert(QStringLiteral("name"), node.displayName.isEmpty() ? node.typeName : node.displayName);
            m.insert(QStringLiteral("typeName"), node.typeName);
            m.insert(QStringLiteral("kind"), QStringLiteral("entity"));
            m.insert(QStringLiteral("visible"), node.visible);
            m.insert(QStringLiteral("locked"), node.locked);
            out.push_back(m);
        }
#else
        Q_UNUSED(want3D);
#endif
        return out;
    }

    Eg::SceneManager* scene = ctx->scene2D.get();
    if (!scene)
        return out;
    const auto topology = SceneTreeBuilder2D::buildTopology(scene);
    LayerManager* layers = ctx->layerManager2D.get();
    for (const auto& row : topology.topLevel)
    {
        const auto meta = SceneTreeBuilder2D::rowMeta(scene, layers, row);
        QVariantMap m;
        m.insert(QStringLiteral("id"), QString::number(static_cast<qlonglong>(row.id)));
        m.insert(QStringLiteral("name"), displayNameForRow(meta));
        m.insert(QStringLiteral("typeName"), meta.typeName);
        m.insert(QStringLiteral("kind"), row.isGroup ? QStringLiteral("group") : QStringLiteral("entity"));
        m.insert(QStringLiteral("visible"), meta.visible);
        m.insert(QStringLiteral("locked"), meta.locked);
        out.push_back(m);
    }
    return out;
}

QVariantList MultiDocService::propertyItems(const QString& documentId) const
{
    QVariantList out;
    const DocumentSceneContext* ctx = resolveContext(documentId);
    const bool want3D = isThreeD(documentId.isEmpty() ? m_activeDocumentId : documentId);
    if (!ctx)
        return out;
    if (want3D)
    {
#if BUILD_UI3D
        if (!ctx->scene3D)
            return out;
        std::vector<EntityId> ids;
        ctx->scene3D->forEachSelectedEntityId([](EntityId id, void* context) {
            static_cast<std::vector<EntityId>*>(context)->push_back(id);
            return true;
        }, &ids);
        if (ids.empty())
            return out;
        SceneEditService3D* edit3D = ctx->services3D ? ctx->services3D->sceneEditService() : nullptr;
        EntityPropertyEditSession3D session(ctx->scene3D.get(), ids, edit3D);
        const PropertyModel model = session.buildModel();
        for (const auto& item : model.items)
            out.push_back(propertyToMap(item));
#endif
        return out;
    }

    if (!ctx->selectionService2D || !ctx->sceneEdit2D)
        return out;
    std::vector<EntityId> ids;
    ctx->selectionService2D->visitSelectedIds(&collectSelectedId2D, &ids);
    if (ids.empty())
        return out;
    EntityPropertyEditSession2D session(ctx->sceneEdit2D.get(), ids);
    const PropertyModel model = session.buildModel();
    for (const auto& item : model.items)
    {
        QVariantMap row = propertyToMap(item);
        row.insert(QStringLiteral("typeName"), model.typeName);
        out.push_back(row);
    }
    return out;
}

int MultiDocService::selectedCount(const QString& documentId) const
{
    const DocumentSceneContext* ctx = resolveContext(documentId);
    const bool want3D = isThreeD(documentId.isEmpty() ? m_activeDocumentId : documentId);
    if (!ctx)
        return 0;
    if (want3D)
    {
#if BUILD_UI3D
        if (!ctx->scene3D)
            return 0;
        int count = 0;
        ctx->scene3D->forEachSelectedEntityId([](EntityId, void* context) {
            ++(*static_cast<int*>(context));
            return true;
        }, &count);
        return count;
#else
        return 0;
#endif
    }
    if (!ctx->selectionService2D)
        return 0;
    std::vector<EntityId> ids;
    ctx->selectionService2D->visitSelectedIds(&collectSelectedId2D, &ids);
    return static_cast<int>(ids.size());
}

QString MultiDocService::selectionSummary(const QString& documentId) const
{
    const int n = selectedCount(documentId);
    if (n <= 0)
        return {};
    return QStringLiteral("%1 selected").arg(n);
}

bool MultiDocService::select(const QString& documentId, const QString& entityId, bool additive)
{
    DocumentSceneContext* ctx = resolveContext(documentId);
    const bool want3D = isThreeD(documentId.isEmpty() ? m_activeDocumentId : documentId);
    if (!ctx)
        return false;
    auto ids = parseIds(entityId);
    if (ids.empty())
        return false;
    if (want3D)
    {
#if BUILD_UI3D
        if (!ctx->scene3D)
            return false;
        if (!additive)
            ctx->scene3D->clearSelection();
        for (EntityId eid : ids)
        {
            if (auto* mesh = ctx->scene3D->findMeshById(eid))
                ctx->scene3D->selectionManager().select(mesh);
        }
        notifyChanged();
        return true;
#else
        return false;
#endif
    }
    if (!ctx->selectionService2D)
        return false;
    if (!additive)
        ctx->selectionService2D->clear();
    const QByteArray utf8 = entityId.toUtf8();
    ctx->selectionService2D->select(utf8.constData());
    notifyChanged();
    return true;
}

bool MultiDocService::setVisible(const QString& documentId, const QString& entityId, bool visible)
{
    DocumentSceneContext* ctx = resolveContext(documentId);
    const bool want3D = isThreeD(documentId.isEmpty() ? m_activeDocumentId : documentId);
    auto ids = parseIds(entityId);
    if (!ctx || ids.empty())
        return false;
    if (want3D)
    {
#if BUILD_UI3D
        SceneEditService3D* edit3D = ctx->services3D ? ctx->services3D->sceneEditService() : nullptr;
        if (!edit3D)
            return false;
        edit3D->setEntitiesVisible(ids, visible);
        notifyChanged();
        return true;
#else
        return false;
#endif
    }
    if (!ctx->sceneEdit2D)
        return false;
    ctx->sceneEdit2D->setEntitiesVisible(ids, visible);
    notifyChanged();
    return true;
}

bool MultiDocService::setLocked(const QString& documentId, const QString& entityId, bool locked)
{
    DocumentSceneContext* ctx = resolveContext(documentId);
    const bool want3D = isThreeD(documentId.isEmpty() ? m_activeDocumentId : documentId);
    auto ids = parseIds(entityId);
    if (!ctx || ids.empty())
        return false;
    if (want3D)
    {
#if BUILD_UI3D
        SceneEditService3D* edit3D = ctx->services3D ? ctx->services3D->sceneEditService() : nullptr;
        if (!edit3D)
            return false;
        edit3D->setEntitiesLocked(ids, locked);
        notifyChanged();
        return true;
#else
        return false;
#endif
    }
    if (!ctx->sceneEdit2D)
        return false;
    ctx->sceneEdit2D->setEntitiesLocked(ids, locked);
    notifyChanged();
    return true;
}

bool MultiDocService::rename(const QString& documentId, const QString& entityId, const QString& name)
{
    DocumentSceneContext* ctx = resolveContext(documentId);
    const bool want3D = isThreeD(documentId.isEmpty() ? m_activeDocumentId : documentId);
    auto ids = parseIds(entityId);
    if (!ctx || ids.empty())
        return false;
    const std::string utf8Name = name.toStdString();
    if (want3D)
    {
#if BUILD_UI3D
        SceneEditService3D* edit3D = ctx->services3D ? ctx->services3D->sceneEditService() : nullptr;
        if (!edit3D)
            return false;
        for (EntityId eid : ids)
            edit3D->renameEntity(eid, utf8Name);
        notifyChanged();
        return true;
#else
        return false;
#endif
    }
    if (!ctx->sceneEdit2D)
        return false;
    for (EntityId eid : ids)
        ctx->sceneEdit2D->renameEntity(eid, utf8Name);
    notifyChanged();
    return true;
}

bool MultiDocService::setProperty(const QString& documentId, const QString& name, const QVariant& value)
{
    DocumentSceneContext* ctx = resolveContext(documentId);
    const bool want3D = isThreeD(documentId.isEmpty() ? m_activeDocumentId : documentId);
    if (!ctx)
        return false;
    PropertyItem item;
    item.name = name;
    item.editable = true;
    if (name == QStringLiteral("Name") || name == QStringLiteral("Text") || name == QStringLiteral("Layer"))
        item.editType = PropertyEditType::Text;
    else if (name == QStringLiteral("Visible") || name == QStringLiteral("Locked"))
        item.editType = PropertyEditType::CheckBox;
    else
        item.editType = PropertyEditType::Number;

    if (want3D)
    {
#if BUILD_UI3D
        if (!ctx->scene3D)
            return false;
        std::vector<EntityId> ids;
        ctx->scene3D->forEachSelectedEntityId([](EntityId id, void* context) {
            static_cast<std::vector<EntityId>*>(context)->push_back(id);
            return true;
        }, &ids);
        if (ids.empty())
            return false;
        SceneEditService3D* edit3D = ctx->services3D ? ctx->services3D->sceneEditService() : nullptr;
        EntityPropertyEditSession3D session(ctx->scene3D.get(), ids, edit3D);
        const bool ok = session.editValue(item, value);
        if (ok)
            notifyChanged();
        return ok;
#else
        return false;
#endif
    }

    if (!ctx->selectionService2D || !ctx->sceneEdit2D)
        return false;
    std::vector<EntityId> ids;
    ctx->selectionService2D->visitSelectedIds(&collectSelectedId2D, &ids);
    if (ids.empty())
        return false;
    EntityPropertyEditSession2D session(ctx->sceneEdit2D.get(), ids);
    const bool ok = session.editValue(item, value);
    if (ok)
        notifyChanged();
    return ok;
}
} // namespace CadUi
