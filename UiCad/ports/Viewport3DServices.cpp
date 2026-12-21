#include "Viewport3DServices.h"

#include "ToolpathXrayControl3D.h"

#include <QObject>
#include <QPointer>

#include <memory>

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#include "UI3D/Edit/SceneEditService3D.h"
#include "UI3D/Edit/UndoRedoManager3D.h"
#include "UI3D/Manager/DocumentManager3D.h"
#include "UI3D/Operation/IOperation3D.h"
#include "UI3D/Operation/OperationBus3D.h"
#include "UI3D/Operation/CommandRegistry3D.h"
#include "UI3D/Render3D/Camera3D.h"
#include "UI3D/Render3D/IViewport3DFacade.h"
#include "Operation/EditOperations3D.h"
#include "UI3D/Service/CameraController3D.h"
#include "UI3D/Service/SceneDocument3D.h"
#include "UI3D/Service/SceneMonitor3D.h"
#include "UI3D/Service/SelectionService3D.h"
#ifdef ENABLE_GEOMODELCORE
    #include "UI3D/Service/BRepModelService3D.h"
#endif
#include "DeleteSelected3DResultApplier.h"
#include "UiCad/Ports/ApplyingAlgorithmService.h"
#include "SceneCommand3DResultApplier.h"
#endif

namespace CadPorts
{
#if BUILD_UI3D
    namespace
    {
        OperationResult3D ok3D()
        {
            OperationResult3D r;
            r.success = true;
            return r;
        }

        bool checkedParam(const OperationRequest3D& req, bool fallback)
        {
            return req.params.contains(QStringLiteral("checked"))
                ? req.params.value(QStringLiteral("checked")).toBool()
                : fallback;
        }

        void registerBasic3DOps(OperationBus3D& bus, ViewDisplayState3D& displayState)
        {
            auto reg = [&bus](OperationId3D id, auto fn) {
                bus.registerOperation(std::make_unique<LambdaOperation3D>(id, std::move(fn)));
            };

            reg(OperationId3D::View_Reset, [](OperationContext3D& ctx, const OperationRequest3D&) {
                if (ctx.renderWidget) ctx.renderWidget->resetView();
                return ok3D();
            });
            reg(OperationId3D::View_FitAll, [](OperationContext3D& ctx, const OperationRequest3D&) {
                if (ctx.renderWidget) ctx.renderWidget->fitAll();
                return ok3D();
            });

            auto regPreset = [&reg](OperationId3D id, Camera3D::ViewPreset preset) {
                reg(id, [preset](OperationContext3D& ctx, const OperationRequest3D&) {
                    if (auto* d = dynamic_cast<UI3D::IViewportDisplay3D*>(ctx.renderWidget))
                    {
                        d->setViewPreset(preset);
                    }
                    else if (ctx.renderWidget)
                    {
                        ctx.renderWidget->resetView();
                    }
                    return ok3D();
                });
            };
            regPreset(OperationId3D::View_Front, Camera3D::ViewPreset::Front);
            regPreset(OperationId3D::View_Back, Camera3D::ViewPreset::Back);
            regPreset(OperationId3D::View_Left, Camera3D::ViewPreset::Left);
            regPreset(OperationId3D::View_Right, Camera3D::ViewPreset::Right);
            regPreset(OperationId3D::View_Top, Camera3D::ViewPreset::Top);
            regPreset(OperationId3D::View_Bottom, Camera3D::ViewPreset::Bottom);
            regPreset(OperationId3D::View_Isometric, Camera3D::ViewPreset::Isometric);
            regPreset(OperationId3D::View_Dimetric, Camera3D::ViewPreset::Dimetric);
            regPreset(OperationId3D::View_Trimetric, Camera3D::ViewPreset::Trimetric);
            regPreset(OperationId3D::View_SEIsometric, Camera3D::ViewPreset::SE_Isometric);
            regPreset(OperationId3D::View_SWIsometric, Camera3D::ViewPreset::SW_Isometric);
            regPreset(OperationId3D::View_NEIsometric, Camera3D::ViewPreset::NE_Isometric);
            regPreset(OperationId3D::View_NWIsometric, Camera3D::ViewPreset::NW_Isometric);

            reg(OperationId3D::View_Wireframe, [](OperationContext3D& ctx, const OperationRequest3D& req) {
                if (auto* d = dynamic_cast<UI3D::IViewportDisplay3D*>(ctx.renderWidget))
                    d->setWireframeMode(checkedParam(req, !d->isWireframeMode()));
                return ok3D();
            });
            reg(OperationId3D::View_Grid, [](OperationContext3D& ctx, const OperationRequest3D& req) {
                if (auto* d = dynamic_cast<UI3D::IViewportDisplay3D*>(ctx.renderWidget))
                    d->setShowGrid(checkedParam(req, !d->isShowGrid()));
                return ok3D();
            });
            reg(OperationId3D::View_BBox, [](OperationContext3D& ctx, const OperationRequest3D& req) {
                if (auto* d = dynamic_cast<UI3D::IViewportDisplay3D*>(ctx.renderWidget))
                    d->setShowBBox(checkedParam(req, !d->isShowBBox()));
                return ok3D();
            });
            reg(OperationId3D::View_Floor, [](OperationContext3D& ctx, const OperationRequest3D& req) {
                if (auto* d = dynamic_cast<UI3D::IViewportDisplay3D*>(ctx.renderWidget))
                    d->setShowFloor(checkedParam(req, !d->isShowFloor()));
                return ok3D();
            });
            reg(OperationId3D::View_ToolpathXray,
                [&displayState](OperationContext3D& ctx, const OperationRequest3D& req) {
                    auto* control = dynamic_cast<CadPorts::ToolpathXrayControl3D*>(ctx.renderWidget);
                    const bool current = control ? control->isToolpathXrayEnabled() : displayState.toolpathXray;
                    const bool checked = checkedParam(req, !current);
                    displayState.toolpathXray = checked;
                    if (control)
                        control->setToolpathXrayEnabled(checked);
                    return ok3D();
                });

            reg(OperationId3D::View_ZoomIn, [](OperationContext3D& ctx, const OperationRequest3D&) {
                if (ctx.renderWidget) { ctx.renderWidget->camera().zoom(1.0f); ctx.renderWidget->requestSceneUpdate(); }
                return ok3D();
            });
            reg(OperationId3D::View_ZoomOut, [](OperationContext3D& ctx, const OperationRequest3D&) {
                if (ctx.renderWidget) { ctx.renderWidget->camera().zoom(-1.0f); ctx.renderWidget->requestSceneUpdate(); }
                return ok3D();
            });

            reg(OperationId3D::Edit_Undo, [](OperationContext3D& ctx, const OperationRequest3D&) {
                // 4b：UI 发意图，经 IResultApplier 执行撤销，不直连 undoManager。
                CadPorts::SceneCommand3DResultApplier applier(CadPorts::SceneCommand3D::Undo, ctx.undoManager, ctx.sceneManager);
                AA::AlgorithmResult r; r.state = AA::AlgorithmState::Succeeded;
                AA::ApplyContext c; c.workbenchId = QStringLiteral("3D"); c.sourceCommandId = QStringLiteral("edit.undo");
                applier.apply(r, c);
                return ok3D();
            });
            reg(OperationId3D::Edit_Redo, [](OperationContext3D& ctx, const OperationRequest3D&) {
                CadPorts::SceneCommand3DResultApplier applier(CadPorts::SceneCommand3D::Redo, ctx.undoManager, ctx.sceneManager);
                AA::AlgorithmResult r; r.state = AA::AlgorithmState::Succeeded;
                AA::ApplyContext c; c.workbenchId = QStringLiteral("3D"); c.sourceCommandId = QStringLiteral("edit.redo");
                applier.apply(r, c);
                return ok3D();
            });
            reg(OperationId3D::Edit_SelectAll, [](OperationContext3D& ctx, const OperationRequest3D&) {
                CadPorts::SceneCommand3DResultApplier applier(CadPorts::SceneCommand3D::SelectAll, ctx.undoManager, ctx.sceneManager);
                AA::AlgorithmResult r; r.state = AA::AlgorithmState::Succeeded;
                AA::ApplyContext c; c.workbenchId = QStringLiteral("3D"); c.sourceCommandId = QStringLiteral("edit.select_all");
                applier.apply(r, c);
                if (ctx.renderWidget) ctx.renderWidget->requestSceneUpdate();
                return ok3D();
            });
            reg(OperationId3D::Edit_ClearSelection, [](OperationContext3D& ctx, const OperationRequest3D&) {
                CadPorts::SceneCommand3DResultApplier applier(CadPorts::SceneCommand3D::ClearSelection, ctx.undoManager, ctx.sceneManager);
                AA::AlgorithmResult r; r.state = AA::AlgorithmState::Succeeded;
                AA::ApplyContext c; c.workbenchId = QStringLiteral("3D"); c.sourceCommandId = QStringLiteral("edit.clear_selection");
                applier.apply(r, c);
                if (ctx.renderWidget) ctx.renderWidget->requestSceneUpdate();
                return ok3D();
            });
            reg(OperationId3D::Edit_Delete, [](OperationContext3D& ctx, const OperationRequest3D&) {
                // 4f 闭环：UI 发意图 → IAlgorithmService::submit → 线程池纯计算 →
                // Qt::QueuedConnection → IResultApplier::apply，不直接删源。
                // 本操作此前把 service/applier 放栈上；异步后必须 shared_ptr 让其活到 onFinished。
                auto applier = std::make_shared<CadPorts::DeleteSelected3DResultApplier>(ctx.sceneEdit);
                auto service = std::make_shared<CadPorts::ApplyingAlgorithmService>(applier.get());
                service->registerAlgorithm(QStringLiteral("edit.delete"),
                    [](const AA::AlgorithmRequest&) {
                        AA::AlgorithmResult r; r.state = AA::AlgorithmState::Succeeded; return r;   // 纯计算：删除意图本身
                    });
                AA::ApplyContext applyCtx;
                applyCtx.workbenchId = QStringLiteral("3D");
                applyCtx.sourceCommandId = QStringLiteral("edit.delete");
                service->setApplyContext(applyCtx);

                QPointer<QObject> renderGuard;
                if (auto* renderObject = dynamic_cast<QObject*>(ctx.renderWidget))
                    renderGuard = QPointer<QObject>(renderObject);
                service->setCallbackGuard(renderGuard.data());

                AA::AlgorithmRequest request;
                request.taskId = QStringLiteral("edit.delete.") + QString::number(reinterpret_cast<quintptr>(&ctx));
                request.algorithmId = QStringLiteral("edit.delete");
                request.workbenchId = QStringLiteral("3D");
                service->submit(request, {}, [service, applier, renderGuard](AA::AlgorithmResult) {
                    // shared_ptr 捕获让 service/applier 活到 onFinished；渲染视口已销毁则不请求刷新。
                    if (!renderGuard)
                        return;
                    if (auto* renderWidget = dynamic_cast<UI3D::IViewportScene3D*>(renderGuard.data()))
                        renderWidget->requestSceneUpdate();
                });
                return ok3D();
            });
        }
    }  // namespace
#endif

    Viewport3DServices::Viewport3DServices(Eg::SceneManager3D* sceneManager)
    {
        setSceneManager(sceneManager);
    }

    Viewport3DServices::~Viewport3DServices() = default;

    void Viewport3DServices::registerEditOperations()
    {
#if BUILD_UI3D
        if (m_operationBus)
            EditOperations3D::registerAll(*m_operationBus);
#endif
    }

    void Viewport3DServices::setSceneManager(Eg::SceneManager3D* sceneManager)
    {
        m_sceneManager = sceneManager;

        // 按依赖逆序释放：monitor → 选择 → 编辑 → 文档管理 → 撤销 → B-Rep → 文档/相机。
        // SceneEditService3D 析构时会从撤销管理器注销，因此必须先于管理器销毁；
        // 撤销命令与编辑服务都借用 B-Rep 服务，故它最后释放。
        m_sceneMonitor.reset();
        m_selectionService.reset();
        m_sceneEditService.reset();
        m_documentManager.reset();
        m_undoRedoManager.reset();
        m_brepService.reset();
        m_document.reset();
        m_camera.reset();
        m_operationBus.reset();

#if BUILD_UI3D
        if (!m_sceneManager)
            return;

        // 撤销栈/文档管理是 3D 编辑服务的依赖；属性面板的字段级编辑会经
        // SceneEditService3D 写入并生成撤销命令。
        m_undoRedoManager = std::make_unique<UndoRedoManager3D>();
        m_documentManager = std::make_unique<DocumentManager3D>();
        m_sceneEditService = std::make_unique<SceneEditService3D>(
            m_sceneManager, m_undoRedoManager.get(), m_documentManager.get());
#ifdef ENABLE_GEOMODELCORE
        // Shell 的 3D 建模操作依赖 BRepModelService3D；bind 同时把服务接到撤销栈，
        // 保证布尔/分割撤销时 B-Rep 能随网格一起恢复。
        m_brepService = std::make_shared<BRepModelService3D>();
        m_sceneEditService->bindBRepService(m_brepService.get());
#endif
        m_selectionService = std::make_unique<SelectionService3D>(m_sceneManager);

        // 场景变更监视器供场景树重建使用；SceneManager3D 的变更回调是单槽，
        // 因此由本类统一持有，场景树只订阅 monitor 的 Qt 信号。
        m_sceneMonitor = std::make_unique<SceneMonitor3D>(nullptr);
        m_sceneMonitor->watch(m_sceneManager);

        // 文档只借用组合根持有的 SceneManager3D；相机由渲染控件注入 Camera3D 后生效。
        m_document = std::make_shared<SceneDocument3D>(m_sceneManager);
        m_camera = std::make_shared<CameraController3D>();

        m_operationBus = std::make_unique<OperationBus3D>();
        OperationContext3D ctx;
        ctx.sceneManager = m_sceneManager;
        ctx.documentManager = m_documentManager.get();
        ctx.undoManager = m_undoRedoManager.get();
        ctx.sceneEdit = m_sceneEditService.get();
#ifdef ENABLE_GEOMODELCORE
        ctx.brepService = m_brepService.get();
#endif
        m_operationBus->setContext(ctx);
        registerBasic3DOps(*m_operationBus, m_displayState);
#ifdef ENABLE_GEOMODELCORE
        // 补齐建模/反选操作：这些命令出现在 3D 工具栏，但不属于基础操作集。
        CommandRegistry3D::registerShellOperations(m_operationBus.get());
#endif
#endif
    }
}  // namespace CadPorts
