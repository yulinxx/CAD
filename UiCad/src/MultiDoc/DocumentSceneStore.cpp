#include "DocumentSceneStore.h"

#include <QCoreApplication>
#include <QTimer>

#include <vector>

#include "Engine2D/Algorithm/FillGeometryUpdater.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/LayerEditService.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Edit/UndoRedoManager.h"
#include "Engine2D/Interaction/HardwareProfileManager.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "UiCad/Document.h"
#include "UiCad/Selection.h"
#include "UiCad/Services.h"
#include "UI/Documents/SceneDocument2D.h"
#include "../ports/DrawnEntity2DResultApplier.h"
#include "../Algorithms/Array/ArrayAlgorithmSlice.h"
#include "UI/Services/SelectionService.h"
#include "UI2D/AlgorithmTaskRegistration2D.h"
#include "UI2D/Operation/AlgorithmRunner.h"
#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Operation/CommandCatalog.h"
#include "Composition/OpRegistryTypes.h"
#include "UI2D/Edit/QtLayerManagerBridge.h"

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#include "../../ports/Viewport3DServices.h"
#include "UI3D/Algorithm/AlgorithmTaskRegistration3D.h"
#include "UI3D/Operation/AlgorithmRunner3D.h"
#include "UI3D/Operation/IOperation3D.h"
#include "UI3D/Operation/OperationBus3D.h"
#include "UI3D/Edit/UndoRedoManager3D.h"
#include "UI3D/Service/SceneMonitor3D.h"
#endif

namespace CadUi
{
    // 绕过 OperationBus 直接入栈的撤销命令，也需要通知本文档总线刷新动作状态。
    class UndoRedoObserverBridge final : public IUndoRedoObserver
    {
    public:
        explicit UndoRedoObserverBridge(OperationBus* bus)
            : m_bus(bus)
        {
        }

        void onUndoStateChanged() override { emit m_bus->undoStateChanged(); }
        void onCanUndoChanged(bool) override {}
        void onCanRedoChanged(bool) override {}

    private:
        OperationBus* m_bus = nullptr;
    };

    namespace
    {
        void handleSceneChanged(void* context)
        {
            auto* store = static_cast<DocumentSceneStore*>(context);
            store->refreshDocumentDirty();
        }
    }

    DocumentSceneContext::DocumentSceneContext() = default;
    DocumentSceneContext::~DocumentSceneContext()
    {
        // 先注销观察者，再按依赖逆序释放服务，避免析构期间回调进入已销毁对象。
        if (scene2D)
            scene2D->setSceneChangedCallback({}, nullptr);
        if (layerManager2D && layerBridge2D)
            layerManager2D->removeObserver(layerBridge2D.get());
        if (undoRedo2D && undoObserver2D)
            undoRedo2D->removeObserver(undoObserver2D.get());
        if (sceneEdit2D && layerManager2D)
            sceneEdit2D->setLayerManager(nullptr);
        if (layerManager2D)
            layerManager2D->setHardwareProfileManager(nullptr);
#if BUILD_UI3D
        algorithmRunner3D.reset();
        algorithmService3D.reset();
        if (services3D && services3D->operationBus())
            services3D->operationBus()->context().renderWidget = nullptr;
        services3D.reset();
        scene3D.reset();
#endif
        // 完成回调共享 ExportService；此处只释放包装器，不强制销毁后台仍在使用的服务。
        exportBinding.reset();
        operationBindings2D.reset();
        operationBus2D.reset();
        algorithmRunner2D.reset();
        algorithmService2D.reset();
        document2D.reset();
        layerBridge2D.reset();
        layerEdit2D.reset();
        selectionService2D.reset();
        sceneEdit2D.reset();
        undoObserver2D.reset();
        undoRedo2D.reset();
        layerManager2D.reset();
        hardwareProfile2D.reset();
        scene2D.reset();
    }
    DocumentSceneStore::DocumentSceneStore()
    {
        QObject::connect(&m_lifecycle, &DocumentLifecycleHost::releaseConfirmed,
            &m_lifecycle, [this](const QString& sessionId, quint64 generation) {
                releaseContext(sessionId, generation);
            });
    }

    DocumentSceneStore::~DocumentSceneStore()
    {
        // Context 内的 edit 服务先于 map 销毁；必须在其失效前撤销单例回调。
        unbindFillGeometry();
        m_contexts.clear();
        m_reportedDirty.clear();
    }

    DocumentSceneContext* DocumentSceneStore::ensureContext(const QString& sessionId)
    {
        if (m_shuttingDown || sessionId.isEmpty() || m_lifecycle.isClosing(sessionId))
            return nullptr;
        if (!m_identity || !m_identity->containsDocument(sessionId))
            return nullptr;
        auto it = m_contexts.find(sessionId);
        if (it != m_contexts.end())
            return it->second.get();
        // 先完整构造 Context，再入表和登记生命周期；半初始化失败不能留下可复用空槽。
        auto context = std::make_unique<DocumentSceneContext>();
        context->documentId = sessionId;
        auto* lifecycle = m_lifecycle.registerDocument(sessionId, m_nextGeneration++);
        context->lifecycle = lifecycle;
        DocumentSceneContext* raw = context.get();
        m_contexts.emplace(sessionId, std::move(context));
        return raw;
    }

    DocumentSceneContext* DocumentSceneStore::ensure2D(const QString& sessionId)
    {
        DocumentSceneContext* slot = ensureContext(sessionId);
        if (!slot)
            return nullptr;
        const bool firstScene = !slot->scene2D;
        if (!slot->scene2D)
        {
            slot->scene2D = std::make_unique<Eg::SceneManager>();
            slot->scene2D->setSceneChangedCallback(&handleSceneChanged, this);
            slot->hardwareProfile2D = std::make_unique<HardwareProfileManager>();
            slot->layerManager2D = std::make_unique<LayerManager>(slot->scene2D.get());
            slot->layerManager2D->setHardwareProfileManager(slot->hardwareProfile2D.get());
            slot->undoRedo2D = std::make_unique<UndoRedoManager>(slot->scene2D.get());
            slot->operationBus2D = std::make_unique<OperationBus>();
            for (const CommandEntry2D& entry : CommandCatalog::commands())
            {
                if (!entry.toolName || entry.operationId == OperationId::None)
                    continue;
                const QString toolName = QString::fromUtf8(entry.toolName);
                slot->operationBus2D->registry().registerOperation(std::make_unique<ResultLambdaOperation>(
                    entry.operationId, [this, sessionId, toolName] {
                        OperationResult result;
                        result.success = m_shared.activateTool
                            && m_shared.activateTool(sessionId, toolName);
                        if (!result.success)
                            result.message = QStringLiteral("The document viewport did not accept the tool.");
                        return result;
                    }));
            }
            slot->undoObserver2D = std::make_unique<UndoRedoObserverBridge>(slot->operationBus2D.get());
            slot->undoRedo2D->addObserver(slot->undoObserver2D.get());
            slot->sceneEdit2D = std::make_unique<SceneEditService>(slot->scene2D.get(), slot->undoRedo2D.get());
            slot->sceneEdit2D->setLayerManager(slot->layerManager2D.get());
            // 4g 批 0：算法结果按 documentId 解析到本文档的事务落库 applier。
            slot->entity2DApplier =
                std::make_unique<CadPorts::DrawnEntity2DResultApplier>(slot->sceneEdit2D.get());
            slot->arrayApplier = std::make_unique<Apr::ArrayResultApplier>(slot->sceneEdit2D.get());
            slot->selectionService2D = std::make_unique<SelectionService>(slot->scene2D.get());
            slot->layerEdit2D = std::make_unique<LayerEditService>(
                slot->layerManager2D.get(), slot->undoRedo2D.get(), slot->scene2D.get());
            slot->layerBridge2D = std::make_unique<QtLayerManagerBridge>(nullptr);
            slot->layerManager2D->addObserver(slot->layerBridge2D.get());
            slot->document2D = std::make_unique<SceneDocument2D>(slot->sceneEdit2D.get());
            slot->algorithmService2D = std::make_unique<AlgorithmApplicationService>();
            AlgorithmTaskRegistration2D::registerAll(*slot->algorithmService2D);
            slot->algorithmRunner2D = std::make_unique<AlgorithmRunner>(
                slot->algorithmService2D.get(), slot->scene2D.get(), slot->sceneEdit2D.get(),
                slot->layerEdit2D.get(), m_shared.unitManager, m_shared.parentWidget);
            const quint64 generation = slot->lifecycle->generation();
            slot->algorithmRunner2D->setTaskLifecycleCallbacks(
                [this, sessionId, generation]() {
                    DocumentLifecycle* current = m_lifecycle.lifecycle(sessionId);
                    return current && current->generation() == generation
                        && m_lifecycle.beginAlgorithmTask(sessionId);
                },
                [this, sessionId, generation]() {
                    DocumentLifecycle* current = m_lifecycle.lifecycle(sessionId);
                    if (current && current->generation() == generation)
                        m_lifecycle.endAlgorithmTask(sessionId);
                });
            if (m_shared.createOperationBindings)
                slot->operationBindings2D = m_shared.createOperationBindings(*slot);
        }
        if (firstScene)
        {
            // 建立初始基线，避免其他文档首次变更时把本上下文的旧状态误报一次。
            m_reportedDirty[sessionId] = slot->scene2D->isDirty();
            if (contextCreated)
                contextCreated(sessionId);
        }
        return slot;
    }

#if BUILD_UI3D
    DocumentSceneContext* DocumentSceneStore::ensure3D(const QString& sessionId)
    {
        DocumentSceneContext* slot = ensureContext(sessionId);
        if (!slot)
            return nullptr;
        if (!slot->scene3D)
        {
            slot->scene3D = std::make_unique<Eg::SceneManager3D>();
            slot->services3D = std::make_unique<CadPorts::Viewport3DServices>(slot->scene3D.get());
            if (!slot->services3D->isValid())
            {
                slot->services3D.reset();
                slot->scene3D.reset();
                return nullptr;
            }
            // 3D 算法服务和总线均属于本文档；不得使用 MainWindow3D/root runner。
            slot->algorithmService3D = std::make_unique<AlgorithmApplicationService>();
            AlgorithmTaskRegistration3D::registerAll(*slot->algorithmService3D);
            slot->algorithmRunner3D = std::make_unique<AlgorithmRunner3D>(
                slot->algorithmService3D.get(), slot->scene3D.get(),
                slot->services3D->sceneEditService(), m_shared.parentWidget);
            const quint64 generation = slot->lifecycle->generation();
            slot->algorithmRunner3D->setTaskLifecycleCallbacks(
                [this, sessionId, generation]() {
                    DocumentLifecycle* current = m_lifecycle.lifecycle(sessionId);
                    return current && current->generation() == generation
                        && m_lifecycle.beginAlgorithmTask(sessionId);
                },
                [this, sessionId, generation]() {
                    DocumentLifecycle* current = m_lifecycle.lifecycle(sessionId);
                    if (current && current->generation() == generation)
                        m_lifecycle.endAlgorithmTask(sessionId);
                });
            // 复用该文档唯一的场景监视器；选择/相机不发 sceneChanged，因此不会误标 dirty。
            // 监视器同时承载选择/相机等非内容通知；dirty 只读取真实写入点维护的场景标志。
            QObject::connect(slot->services3D->sceneMonitor(), &SceneMonitor3D::sceneChanged,
                slot->services3D->sceneMonitor(), [this]() { refreshDocumentDirty(); });
            QObject::connect(slot->services3D->undoRedoManager(), &UndoRedoManager3D::stateChanged,
                slot->services3D->undoRedoManager(), [this]() { refreshDocumentDirty(); });
            m_reportedDirty.erase(sessionId);
            refreshDocumentDirty();
            OperationBus3D* operationBus = slot->services3D->operationBus();
            // 补齐全选、变换与微调等既有编辑操作；撤销、删除等已由 Viewport3DServices 注册，
            // 注册表采用先到优先，因此不会替换这些文档安全实现。
            slot->services3D->registerEditOperations();
            operationBus->context().algorithmRunner = slot->algorithmRunner3D.get();
            const auto registerAlgorithm = [operationBus](OperationId3D operation) {
                operationBus->registerOperation(std::make_unique<LambdaOperation3D>(operation,
                    [operation](OperationContext3D& ctx, const OperationRequest3D& request) {
                        OperationResult3D result;
                        if (!ctx.algorithmRunner || !ctx.sceneManager || ctx.sceneManager->isEmpty())
                            return result;
                        ctx.algorithmRunner->runForOperation(operation, request);
                        result.success = true;
                        result.phase = Cmd::OperationPhase::Started;
                        return result;
                    }));
            };
#ifdef ENABLE_NESTING
            registerAlgorithm(OperationId3D::Algo_NestingFromMesh);
#endif
#ifdef ENABLE_ENGRAVING
            registerAlgorithm(OperationId3D::Algo_ReliefEngraving);
#endif
            if (context3DReady)
                context3DReady(sessionId);
        }
        return slot;
    }
#endif

    DocumentSceneContext* DocumentSceneStore::find(const QString& sessionId)
    {
        if (m_shuttingDown || m_lifecycle.isClosing(sessionId)
            || (m_identity && !m_identity->containsDocument(sessionId)))
            return nullptr;
        return findForTeardown(sessionId);
    }

    const DocumentSceneContext* DocumentSceneStore::find(const QString& sessionId) const
    {
        if (m_shuttingDown || m_lifecycle.isClosing(sessionId)
            || (m_identity && !m_identity->containsDocument(sessionId)))
            return nullptr;
        const auto it = m_contexts.find(sessionId);
        return it == m_contexts.end() ? nullptr : it->second.get();
    }

    DocumentSceneContext* DocumentSceneStore::findForTeardown(const QString& sessionId)
    {
        const auto it = m_contexts.find(sessionId);
        return it == m_contexts.end() ? nullptr : it->second.get();
    }

    DocumentSceneContext* DocumentSceneStore::activeContext()
    {
        if (!m_identity)
            return nullptr;
        return find(m_identity->activeDocumentId());
    }

    const DocumentSceneContext* DocumentSceneStore::activeContext() const
    {
        if (!m_identity)
            return nullptr;
        return find(m_identity->activeDocumentId());
    }

    bool DocumentSceneStore::activeIsThreeD() const
    {
        return m_identity && m_identity->isThreeD(m_identity->activeDocumentId());
    }

    void DocumentSceneStore::rebindActiveFillGeometry()
    {
        DocumentSceneContext* ctx = activeContext();
        SceneEditService* nextEdit = (ctx && !activeIsThreeD()) ? ctx->sceneEdit2D.get() : nullptr;
        if (nextEdit == m_fillGeometryEdit)
            return;
        // detach 在 Engine 内部注销旧 edit 的回调，避免客户层直接调用未导出方法。
        Eg::FillGeometryUpdater::instance().detach();
        m_fillGeometryEdit = nullptr;
        if (nextEdit)
        {
            Eg::FillGeometryUpdater::instance().initialize(
                ctx->scene2D.get(), ctx->layerManager2D.get(), nextEdit);
            Eg::FillGeometryUpdater::instance().setDeferredDispatcher([](std::function<void()> task) {
                QTimer::singleShot(0, QCoreApplication::instance(), std::move(task));
            });
            m_fillGeometryEdit = nextEdit;
        }
        else
        {
            Eg::FillGeometryUpdater::instance().detach();
        }
    }

    void DocumentSceneStore::unbindFillGeometry()
    {
        if (!m_fillGeometryEdit)
            return;
        m_fillGeometryEdit = nullptr;
        Eg::FillGeometryUpdater::instance().detach();
    }

    DocumentLifecycle* DocumentSceneStore::lifecycle(const QString& sessionId) const
    {
        return m_lifecycle.lifecycle(sessionId);
    }

    void DocumentSceneStore::closeDocument(const QString& sessionId)
    {
        m_lifecycle.closeDocument(sessionId);
    }

    void DocumentSceneStore::beginShutdown()
    {
        if (m_shuttingDown)
            return;
        m_shuttingDown = true;
        // 先断开单例输入和活动场景快照；已有异步任务仍可安全完成并走释放回调。
        unbindFillGeometry();
        for (const auto& entry : m_contexts)
            m_lifecycle.closeDocument(entry.first);
        if (m_contexts.empty())
        {
            m_shutdownNotified = true;
            if (shutdownCompleted)
                shutdownCompleted();
        }
    }

    void DocumentSceneStore::refreshDocumentDirty()
    {
        for (auto& entry : m_contexts)
        {
            const QString& id = entry.first;
            DocumentSceneContext& context = *entry.second;
            if (m_lifecycle.isClosing(id))
                continue;
            bool dirty = context.scene2D && context.scene2D->isDirty();
#if BUILD_UI3D
            dirty = dirty || (context.scene3D && context.scene3D->isDirty());
#endif
            if (!context.scene2D && !context.scene3D)
                continue;
            auto reported = m_reportedDirty.find(id);
            if (reported != m_reportedDirty.end() && reported->second == dirty)
                continue;
            m_reportedDirty[id] = dirty;
            if (documentDirtyChanged)
                documentDirtyChanged(id, dirty);
        }
    }

    void DocumentSceneStore::setViewportAttached(const QString& sessionId, bool attached)
    {
        m_lifecycle.setViewportAttached(sessionId, attached);
    }

    void DocumentSceneStore::markViewportDetached(const QString& sessionId)
    {
        m_lifecycle.markViewportDetached(sessionId);
    }

    void DocumentSceneStore::releaseContext(const QString& sessionId, quint64 generation)
    {
        auto it = m_contexts.find(sessionId);
        if (it == m_contexts.end())
        {
            m_lifecycle.releaseLifecycle(sessionId, generation);
            return;
        }
        if (m_fillGeometryEdit && it->second->sceneEdit2D.get() == m_fillGeometryEdit)
            unbindFillGeometry();
        if (contextReleasing)
            contextReleasing(sessionId);
        it = m_contexts.find(sessionId);
        if (it != m_contexts.end())
            m_contexts.erase(it);
        m_reportedDirty.erase(sessionId);
        m_lifecycle.releaseLifecycle(sessionId, generation);
        if (m_shuttingDown && m_contexts.empty() && !m_shutdownNotified)
        {
            m_shutdownNotified = true;
            if (shutdownCompleted)
                shutdownCompleted();
        }
    }

    void DocumentSceneStore::remove(const QString& sessionId)
    {
        // 仅供组合层退出清理；正常关闭必须经过 closeDocument + 释放闸门。
        auto it = m_contexts.find(sessionId);
        if (it != m_contexts.end() && m_fillGeometryEdit
            && it->second->sceneEdit2D.get() == m_fillGeometryEdit)
        {
            unbindFillGeometry();
        }
        if (contextReleasing)
            contextReleasing(sessionId);
        m_contexts.erase(sessionId);
        m_reportedDirty.erase(sessionId);
        if (DocumentLifecycle* item = m_lifecycle.lifecycle(sessionId))
            m_lifecycle.releaseLifecycle(sessionId, item->generation());
    }

} // namespace CadUi

