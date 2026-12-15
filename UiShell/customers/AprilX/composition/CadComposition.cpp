#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadComposition.h"

#include <QMainWindow>

#include "Composition/AlgorithmOperationRegistry.h"
#include "Composition/ApplicationCompositionRoot.h"
#include "Composition/EditOperationRegistry.h"
#include "Composition/ViewOperationRegistry.h"
#include "Import/ImportService.h"
#include "Import/ImportOptions.h"
#include "UiShell/Assembly/HostWindow.h"
#include "ports/CadCommandPort.h"
#include "ports/DocumentExportBinding.h"
#include "Composition/ImportExportServiceSetup.h"
#include "ports/CadDocumentViewportFactory.h"

namespace AprX
{
    CadWiring::CadWiring() = default;
    CadWiring::~CadWiring() = default;

    bool buildAndWireCad(CadWiring& wiring, CadCommandPort& port, CadDocumentViewportFactory& documents)
    {
        // 组合根只有一个 owner：本客户的 CadWiring。不再查进程级单例，
        // 避免隐式共享或与 April 的组合根出现两份状态。
        if (!wiring.ownedRoot)
            wiring.ownedRoot = std::make_unique<ApplicationCompositionRoot>();
        ApplicationCompositionRoot* root = wiring.ownedRoot.get();

        // 主窗口由 UiShell 在 createCustomerModule() 之前发布；组合根只借用指针。
        root->setMainWindow(AA::hostMainWindow());
        if (!root->isBuilt())
            root->build();

        wiring.root = root;
        wiring.built = root->isBuilt();
        if (!wiring.built)
            return false;

        DefaultViewportFactory& factory = wiring.viewportFactory;
        factory.setSceneDocument2D(root->document2D());
        factory.setOperationBus(root->operationBus());
        factory.setSelectionService(root->selectionService());
        factory.setLayerManager(root->layerManager());
        factory.setLayerManagerBridge(root->layerManagerBridge());
        // 视图命令（zoom_in/out/fit/reset/pan）的唯一落点是组合根动作中枢，必须注入。
        factory.setViewportActionHub(root->viewportActionHub());
        // AprilX 的 3D 场景只能来自文档 Context，禁止把 root 3D 作为隐式回退。

        DocumentSharedServices shared;
        shared.clipboard = root->clipboard();
        shared.viewportActionHub = root->viewportActionHub();
        shared.stateCenter = root->stateCenter();
        shared.unitManager = root->unitManager();
        shared.parentWidget = root->mainWindow();
        CadDocumentViewportFactory* documentViewports = &documents;
        shared.activateTool = [documentViewports](const QString& documentId, const QString& toolName) {
            CadPorts::ICadViewport* viewport = documentViewports->viewportForDocument(documentId);
            return viewport && viewport->setActiveTool(toolName);
        };
        ImportDispatcher* importDispatcher = root->importDispatcher();
        ExportDispatcher* exportDispatcher = root->exportDispatcher();
        DocumentSceneStore* sceneStore = &documents.sceneStore();
        shared.createOperationBindings = [shared, importDispatcher, exportDispatcher, sceneStore](DocumentSceneContext& context)
            -> std::unique_ptr<IDocumentOperationBindings>
        {
            struct Bindings final : IDocumentOperationBindings
            {
                std::unique_ptr<EditOperationRegistry> edit;
                std::unique_ptr<ViewOperationRegistry> view;
                std::unique_ptr<AlgorithmOperationRegistry> algorithm;
                std::unique_ptr<ImportService> importService;

                bool importFile(const QString& path, QString* error) override
                {
                    ImportOptions options;
                    options.importAsNewDocument = false;
                    options.autoFit = true;
                    const ImportResult result = importService->importFile(path, options);
                    if (!result.success && error)
                        *error = result.message;
                    return result.success;
                }
            };
            auto bindings = std::make_unique<Bindings>();
            bindings->importService = std::make_unique<ImportService>();
            bindings->importService->setDispatcher(importDispatcher);
            bindings->importService->setSceneManager(context.scene2D.get());
            bindings->importService->setEditService(context.sceneEdit2D.get());
            bindings->importService->setLayerManager(context.layerManager2D.get());
            bindings->importService->setAllowMeshFallbackTo2D(false);
            const QString documentId = context.documentId;
            ImportService* importService = bindings->importService.get();
            bindings->importService->setEnsureScene3DCallback(
                [sceneStore, documentId, importService]() -> Eg::SceneManager3D* {
#if BUILD_UI3D
                    DocumentSceneContext* current = sceneStore->ensure3D(documentId);
                    if (!current)
                        return nullptr;
                    // 3D 子域按需创建；同时补齐可撤销写入服务，避免 mesh 导入退化为无历史直写。
                    importService->setSceneManager3D(current->scene3D.get());
                    importService->setSceneEditService3D(current->services3D->sceneEditService());
                    return current->scene3D.get();
#else
                    return nullptr;
#endif
                });
            context.exportBinding = std::make_unique<DocumentExportBinding>(context, exportDispatcher,
                [layerManager = context.layerManager2D.get()]() {
                    return aprSetupCaptureMachiningSnapshot(layerManager);
                });
            bindings->edit = std::make_unique<EditOperationRegistry>(
                context.operationBus2D.get(), context.sceneEdit2D.get(), context.undoRedo2D.get(),
                shared.clipboard, nullptr, shared.viewportActionHub, shared.stateCenter,
                context.layerEdit2D.get(), shared.unitManager, shared.parentWidget,
                shared.captureService);
            bindings->view = std::make_unique<ViewOperationRegistry>(
                context.operationBus2D.get(), shared.viewportActionHub, shared.stateCenter,
                context.layerEdit2D.get(), shared.unitManager, shared.captureService,
                shared.parentWidget);
            bindings->algorithm = std::make_unique<AlgorithmOperationRegistry>(
                context.operationBus2D.get(), context.algorithmRunner2D.get(),
                context.sceneEdit2D.get(), shared.parentWidget);
            bindings->edit->registerAll();
            bindings->view->registerAll();
            bindings->algorithm->registerAll();
            return bindings;
        };
        documents.sceneStore().setSharedServices(shared);
        documents.setViewportFactory(&factory);
        return true;
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
