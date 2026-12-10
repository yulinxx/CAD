#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadComposition.h"

#include "Composition/ApplicationCompositionRoot.h"
#include "UiShell/Assembly/HostWindow.h"
#include "ports/CadCommandPort.h"
#include "ports/CadDocumentViewportFactory.h"

namespace AprX
{
    CadWiring::CadWiring() = default;
    CadWiring::~CadWiring() = default;

    bool buildAndWireCad(CadWiring& wiring, CadCommandPort& port, CadDocumentViewportFactory& documents)
    {
        ApplicationCompositionRoot* root = ApplicationCompositionRoot::instance();
        if (!root)
        {
            wiring.ownedRoot = std::make_unique<ApplicationCompositionRoot>();
            root = wiring.ownedRoot.get();
        }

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
        factory.setSceneManager3D(root->sceneManager3D());

        port.setBus(root->operationBus());
        port.setImportService(root->importService());
#if BUILD_UI3D
        port.setBus3D(factory.services3D().operationBus());
#endif
        documents.setViewportFactory(&factory);
        return true;
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
