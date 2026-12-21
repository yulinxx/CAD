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
#include "UiCad/Ports/CompositionPorts.h"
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

        // build() 之后 Runtime 才产出真实 CadServices；视口工厂必须在此时绑定 Services，
        // 提前绑定会拿到 NullServices 并退回占位面。
        documents.attach(runtime);

        // S3 ③：共享服务组装已收进 UiCad::MultiDocService::ensureSharedServices()
        // （unitManager/capture/dispatcher/activateTool/createOperationBindings 全部自取），
        // 客户不再拼 DocumentSharedServices，也不再持有 store。
        CadUi::Services* servicesPtr = &services;
        ports->setWorkbenchIdProvider([servicesPtr]() {
            const QString id = servicesPtr->multiDocument().activeDocumentId();
            if (id.isEmpty())
                return QString();
            return servicesPtr->multiDocument().isThreeD(id)
                ? QStringLiteral("3D") : QStringLiteral("2D");
        });
        return true;
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
