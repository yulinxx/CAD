#include "DocumentOperationBindings.h"

#include "Composition/AlgorithmOperationRegistry.h"
#include "Algorithms/Nesting3D/NestingFromMeshAlgorithmSlice3D.h"
#include "Composition/EditOperationRegistry.h"
#include "Composition/ImportExportServiceSetup.h"
#include "Composition/ViewOperationRegistry.h"
#include "Engine2D/Edit/UndoRedoManager.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Export/ExportDispatcher.h"
#include "Import/ImportDispatcher.h"
#include "Import/ImportOptions.h"
#include "Import/ImportResult.h"
#include "Import/ImportService.h"
#include "UiCad/Services.h"
#include "UiCad/View.h"
#include "UI2D/Manager/UnitManager.h"
#include "DocumentExportBinding.h"
#include "DocumentSceneStore.h"

#if BUILD_UI3D
#include "../../ports/Viewport3DServices.h"
#endif

namespace CadUi
{
    std::unique_ptr<IDocumentOperationBindings> createDocumentOperationBindings(
        DocumentSceneContext& context, const DocumentSharedServices& shared,
        DocumentSceneStore& store)
    {
        struct Bindings final : IDocumentOperationBindings
        {
            std::unique_ptr<EditOperationRegistry> edit;
            std::unique_ptr<ViewOperationRegistry> view;
            std::unique_ptr<AlgorithmOperationRegistry> algorithm;
            std::unique_ptr<ImportService> importService;

            bool importFile(const QString& path, QString* error) override
            {
                return importFileWithResult(path, error, nullptr);
            }

            bool importFileWithResult(const QString& path, QString* error, QString* workbenchId) override
            {
                if (!importService)
                {
                    if (error)
                        *error = QStringLiteral("Import service is unavailable for this document.");
                    if (workbenchId)
                        workbenchId->clear();
                    return false;
                }
                ImportOptions options;
                options.importAsNewDocument = false;
                options.autoFit = true;
                const ::ImportResult result = importService->importFile(path, options);
                if (!result.success && error)
                    *error = result.message;
                if (workbenchId)
                    *workbenchId = result.success ? result.usedWorkbenchId : QString();
                return result.success;
            }
        };

        auto bindings = std::make_unique<Bindings>();

        // 每个文档一份导入服务：dispatcher 共享，场景/编辑/图层指向本文档。
        bindings->importService = std::make_unique<ImportService>();
        bindings->importService->setDispatcher(shared.importDispatcher);
        bindings->importService->setSceneManager(context.scene2D.get());
        bindings->importService->setEditService(context.sceneEdit2D.get());
        bindings->importService->setLayerManager(context.layerManager2D.get());
        bindings->importService->setAllowMeshFallbackTo2D(false);
        const QString documentId = context.documentId;
        ImportService* importService = bindings->importService.get();
        bindings->importService->setEnsureScene3DCallback(
            [&store, documentId, importService]() -> Eg::SceneManager3D* {
#if BUILD_UI3D
                DocumentSceneContext* current = store.ensure3D(documentId);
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

        context.exportBinding = std::make_unique<DocumentExportBinding>(
            context, shared.exportDispatcher,
            [layerManager = context.layerManager2D.get()]() {
                return aprSetupCaptureMachiningSnapshot(layerManager);
            });

        bindings->edit = std::make_unique<EditOperationRegistry>(
            context.operationBus2D.get(), context.sceneEdit2D.get(), context.undoRedo2D.get(),
            shared.clipboard, nullptr, shared.viewportActionHub,
            context.layerEdit2D.get(), shared.unitManager, shared.parentWidget,
            shared.captureService);
        bindings->view = std::make_unique<ViewOperationRegistry>(
            context.operationBus2D.get(), shared.viewportActionHub,
            context.layerEdit2D.get(), shared.unitManager, shared.captureService,
            shared.parentWidget);
        bindings->algorithm = std::make_unique<AlgorithmOperationRegistry>(
            context.operationBus2D.get(), context.algorithmRunner2D.get(),
            context.sceneEdit2D.get(), shared.parentWidget, shared.algorithmHost,
            context.documentId);
        bindings->edit->registerAll();
        bindings->view->registerAll();
        bindings->algorithm->registerAll();
#if BUILD_UI3D
#ifdef ENABLE_NESTING
        // 4g 批 6：网格套料操作由 UiCad 注册到逐文档 3D 操作总线（3D 场景/撤销栈属于文档）。
        if (context.services3D && context.services3D->operationBus() && shared.algorithmHost)
        {
            Apr::registerNestingFromMeshOperation(*context.services3D->operationBus(),
                *shared.algorithmHost, shared.parentWidget, context.documentId);
        }
#endif
#endif
        return bindings;
    }
} // namespace CadUi

