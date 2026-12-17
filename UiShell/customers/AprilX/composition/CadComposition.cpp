#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadComposition.h"

#include <QMainWindow>
#include <QWidget>

#include "UiShell/Assembly/HostWindow.h"
#include "ports/CadCommandPort.h"
#include "ports/CadDocumentViewportFactory.h"
#include "ports/DocumentOperationBindings.h"
#include "UiCad/Ports/CompositionPorts.h"
#include "UiCad/Ports/DocumentOperations.h"
#include "UiCad/ProductInfo.h"
#include "UiCad/Runtime.h"
#include "UiCad/Services.h"

namespace AprX
{
    CadWiring::CadWiring() = default;
    CadWiring::~CadWiring() = default;

    bool buildAndWireCad(CadWiring& wiring, CadUi::Runtime& runtime,
                         CadCommandPort& port, CadDocumentViewportFactory& documents)
    {
        Q_UNUSED(port);

        // 主窗口由 UiShell 在 createCustomerModule() 之前发布；Runtime 是组合根的唯一 owner。
        CadUi::ProductInfo productInfo;
        productInfo.applicationName = QStringLiteral("AprilX");
        productInfo.organizationName = QStringLiteral("AprilX");
        productInfo.fileFilterName = QStringLiteral("AprilX CAD File");
        productInfo.screenshotsSubdir = QStringLiteral("AprilX/Screenshots");
        wiring.built = runtime.build(AA::hostMainWindow(), productInfo);

        CadUi::Services& services = runtime.services();
        auto* ports = dynamic_cast<CadUi::CompositionPorts*>(&services);
        wiring.services = &services;
        wiring.ports = ports;
        if (!wiring.built || !ports)
            return false;

        CadPorts::DefaultViewportFactory& factory = wiring.viewportFactory;
        factory.setSceneDocument2D(ports->document2D());
        factory.setOperationBus(ports->operationBus2D());
        factory.setSelectionService(ports->selectionService());
        factory.setLayerManager(ports->layerManager());
        factory.setLayerManagerBridge(ports->layerManagerBridge());
        // 视图命令（zoom_in/out/fit/reset/pan）的唯一落点是组合根动作中枢，必须注入。
        factory.setViewportActionHub(ports->viewportActionHub());
        // AprilX 的 3D 场景只能来自文档 Context，禁止把 root 3D 作为隐式回退。

        auto* clipboard = ports->clipboard2D();
        auto* viewportActionHub = ports->viewportActionHub();
        QWidget* parentWidget = AA::hostMainWindow();

        // 共享服务全部经 UiCad 端口取得；客户不再接触组合根。
        const CadUi::DocumentOperationServices operations =
            CadUi::documentOperationServices(services);

        DocumentSharedServices shared;
        shared.clipboard = clipboard;
        shared.viewportActionHub = viewportActionHub;
        shared.parentWidget = parentWidget;
        shared.unitManager = operations.unitManager;
        shared.captureService = operations.captureService;
        shared.importDispatcher = operations.importDispatcher;
        shared.exportDispatcher = operations.exportDispatcher;
        DocumentSceneStore* sceneStore = &documents.sceneStore();
        ports->setWorkbenchIdProvider([sceneStore]() {
            if (!sceneStore->activeContext())
                return QString();
            return sceneStore->activeIsThreeD()
                ? QStringLiteral("3D") : QStringLiteral("2D");
        });
        shared.createOperationBindings = [sceneStore](DocumentSceneContext& context)
            -> std::unique_ptr<IDocumentOperationBindings>
        {
            const DocumentSharedServices shared = sceneStore->sharedServices();
            return createDocumentOperationBindings(context, shared, *sceneStore);
        };
        documents.sceneStore().setSharedServices(shared);
        documents.setViewportFactory(&factory);
        return true;
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
