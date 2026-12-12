#include "UiShell/Contract/CustomerModule.h"

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#include <QCoreApplication>
#include <QFile>

#include <memory>

#include "UiShell/Contract/BuildFingerprint.h"
#include "UiShell/Contract/IRuntimeBinding.h"
#include "UiShell/Assembly/IShellRuntime.h"
#include "UiDialogs/AboutDialogs.h"

#include "bridge/AprilXBridge.h"
#include "commands/AprilXCommandSink.h"
#include "commands/Commands.h"
#include "laser/LaserJobController.h"
#include "model/DocumentManager.h"
#include "panels/MultiDocCenterView.h"
#include "ports/NullCadCommandPort.h"
#include "ports/NullLaserProcessPort.h"
#include "ports/NullSceneBindingPort.h"
#include "ports/PlaceholderViewportFactory.h"
#include "qml/QmlPanelFactory.h"

#if APRILX_WITH_CAD_APPLICATION
#include <QApplication>
#include <QTimer>

#include "AppPathManager.h"
#include "Runtime/LicensingBootstrap.h"
#include "Startup/AprilShellStartup.h"
#include "Ut/FileUtils.h"
#include "composition/CadComposition.h"
#include "ports/CadCommandPort.h"
#include "ports/CadDocumentViewportFactory.h"
#include "ports/CadLaserProcessPort.h"
#include "ports/CadSceneBindingPort.h"
#endif

static void UiInitAprilXResources()
{
    Q_INIT_RESOURCE(aprilx);
    Q_INIT_RESOURCE(UiAprilXProfile);   // 内嵌 profile（ui.json），由 UiCustomerProfile 生成
}

// 注意：不做 GoodLaser 式的 QQuickWidget 预热——AprilX 的 QML 面板全部在装配期
// 创建（无需运行时预热防闪），且离屏预热控件（deleteLater 滞留）与真实 GL 视口
// 的上下文共存会导致启动崩溃（实测：AV @ float 1.0 位模式地址）。

namespace AprX
{
    namespace
    {
        QString customerDisplayName()
        {
            return QStringLiteral("AprilX");
        }

        // 本客户全部部件的组合根（合成复用：只组合，不从任何客户基类继承）。
        // 【声明顺序】成员逆序析构：bridge/sink/center 等视图必须先于 manager/ports 销毁，
        // 故 manager 与 ports 声明在最前（最后析构），与 April 的 ModuleParts 同一约定。
        class ModuleParts final : public AA::IApiObject, public AA::IRuntimeBinding
        {
        public:
            DocumentManager documents;
#if APRILX_WITH_CAD_APPLICATION
            // 组合根/视口工厂声明在最前：逆序析构时最后释放，保证中心控件先解绑。
            CadWiring cadWiring;
            CadCommandPort cadPort;
            CadDocumentViewportFactory cadViewportFactory;
            CadSceneBindingPort scenePort;
            CadLaserProcessPort laserPort;
#else
            NullCadCommandPort cadPort;
            NullSceneBindingPort scenePort;
            NullLaserProcessPort laserPort;
#endif
            LaserJobController laser{ &laserPort };
            Commands commands;
            AprilXCommandSink sink;
            AprilXBridge bridge;
            PlaceholderViewportFactory viewportFactory;
            MultiDocCenterViewProvider centerView;
            QmlPanelFactory qmlPanels;
            AA::about::AboutDialogFactory aboutDialog;

            // 外壳运行时可能先于本部件销毁：回调先查令牌并读当前 runtime 指针（April 同款做法）。
            std::shared_ptr<bool> alive = std::make_shared<bool>(true);
            AA::IShellRuntime* runtime = nullptr;
            QMetaObject::Connection statusConnection;

            ~ModuleParts() override
            {
                *alive = false;
            }

            void destroy() override
            {
                delete this;   // 在客户库内释放，不跨 CRT
            }

            void bindRuntime(AA::IShellRuntime* shellRuntime) override
            {
                QObject::disconnect(statusConnection);
                statusConnection = {};
                runtime = shellRuntime;
                sink.setShellRuntime(shellRuntime);
                if (!shellRuntime)
                    return;
                const auto aliveToken = alive;
                statusConnection = QObject::connect(&bridge, &AprilXBridge::statusMessage, &bridge,
                    [this, aliveToken](const QString& text) {
                        if (*aliveToken && runtime)
                            runtime->showMessage(text);
                    });
                if (DocumentSession* active = documents.activeDocument())
                    runtime->setActiveWorkbenchId(active->kindText());
            }
        };
    }  // namespace
}  // namespace AprX

#if APRILX_WITH_CAD_APPLICATION
namespace
{
    // 与 April 相同的产品启动策略（复用 Main 的 aprilShell*，客户只决定调用时机）。
    void AprilXAfterBootstrap()
    {
        aprilShellAfterBootstrap();
        QTimer::singleShot(0, []() {
            // 开发机跳过开关（与 APR_DISABLE_CRASH_HANDLER 同模式，默认关）：
            // AprilX 尚无以本产品名签发的许可证（April 的许可按应用名隔离），
            // 本地联调以 APRILX_SKIP_LICENSE_GATE=1 启动；正式发布必须走许可闸门。
            if (qEnvironmentVariableIntValue("APRILX_SKIP_LICENSE_GATE") != 0)
                return;
            const QString configDir =
                QString::fromUtf8(Ut::FileUtils::pathToUtf8(AppPathManager::configDir()).c_str());
            const int rc = LicensingBootstrap::runGate(configDir);
            if (rc != 0)
                QApplication::exit(rc);
        });
    }

    void AprilXShutdown()
    {
        aprilShellShutdown();
    }
}  // namespace
#endif

namespace AA
{
    const char* customerBuildFingerprint() noexcept
    {
        return UI_BUILD_FINGERPRINT;
    }

    CustomerModule createCustomerModule()
    {
        UiInitAprilXResources();
        // 自绘 QML 控件依赖 Basic 样式（与示例框架一致）。
        qputenv("QT_QUICK_CONTROLS_STYLE", QByteArrayLiteral("Basic"));
#if APRILX_WITH_CAD_APPLICATION
        // 实测（Qt 6.12/Win）：QQuickWidget 默认 RHI 后端初始化后，RenderWidget 的
        // WGL 上下文建不起来（context()==nullptr，视口黑屏且无任何日志）。
        // 软件后端下两者共存正常，故 CAD 开启时默认强制 software（用户已设环境变量时尊重之）。
        // 代价：QML 面板走 CPU 渲染——AprilX 的 QML 都是静态控件，可接受。
        if (!qEnvironmentVariableIsSet("QT_QUICK_BACKEND"))
            qputenv("QT_QUICK_BACKEND", QByteArrayLiteral("software"));
#endif

#if APRILX_WITH_CAD_APPLICATION
        // 产品级初始化（路径/日志/崩溃捕获）与 April 共用同一入口；失败则不创建模块。
        if (aprilShellPostAppInit(0, nullptr) != 0)
            return {};
#endif

        auto* parts = new AprX::ModuleParts();

        // ---- 组合：只在这里把具体实现接到端口上（DIP 的落点） ----
        parts->bridge.setDocumentManager(&parts->documents);
        parts->bridge.setCommandInvoker(&parts->commands);
        parts->bridge.setLaserController(&parts->laser);
        parts->bridge.setCadPort(&parts->cadPort);
        parts->bridge.setSceneBindingPort(&parts->scenePort);

        parts->sink.setDocumentManager(&parts->documents);
        parts->sink.setLaserController(&parts->laser);
        parts->sink.setCadPort(&parts->cadPort);
        parts->commands.setSink(&parts->sink);

        // 引擎命令置灰由端口连接态决定：Null 端口恒假（Phase 1），CadCommandPort 建根后为真；
        // 文档/激光/外壳命令不受影响。
        auto* cadPort = &parts->cadPort;
        parts->commands.setStateResolver([cadPort](const QString& commandId, AA::CommandStatus& status) {
            if (!cadPort->isConnected() && AprX::AprilXCommandSink::isCadCommand(commandId))
                status.bEnabled = false;
        });

#if APRILX_WITH_CAD_APPLICATION
        // 构建 CadApplication 组合根并注入真实视口工厂/命令端口；失败回退占位面（工厂内部已处理）。
        AprX::buildAndWireCad(parts->cadWiring, parts->cadPort, parts->cadViewportFactory);
        parts->cadViewportFactory.setDocumentManager(&parts->documents);
        parts->cadViewportFactory.setBridge(&parts->bridge);
        parts->cadPort.setDocumentViewportFactory(&parts->cadViewportFactory);
        parts->scenePort.attach(parts->cadWiring.root);
        parts->scenePort.setSceneEditService3D(parts->cadWiring.viewportFactory.services3D().sceneEditService());
        parts->scenePort.setSceneStore(&parts->cadViewportFactory.sceneStore());
        parts->laserPort.attach(parts->cadWiring.root);
#endif

        parts->viewportFactory.setBridge(&parts->bridge);
        parts->centerView.setDocumentManager(&parts->documents);
#if APRILX_WITH_CAD_APPLICATION
        parts->centerView.setViewportFactory(&parts->cadViewportFactory);
#else
        parts->centerView.setViewportFactory(&parts->viewportFactory);
#endif
        parts->centerView.setBridge(&parts->bridge);
        parts->qmlPanels.setBridge(&parts->bridge);

        QObject::connect(&parts->sink, &AprX::AprilXCommandSink::statusMessage,
            &parts->bridge, &AprX::AprilXBridge::setStatusText);
        QObject::connect(&parts->sink, &AprX::AprilXCommandSink::confirmCloseRequested,
            &parts->bridge, &AprX::AprilXBridge::requestClose);

        // 默认打开一个 2D 文档，使首次启动即进入激光加工工作台而不是空白桌面。
        parts->documents.createDocument(AprX::DocumentKind::TwoD);

        CustomerModule module;
        module.owner = parts;
        module.strId = QStringLiteral("aprilx");
        module.strDisplayName = AprX::customerDisplayName();
        module.displayNameFn = &AprX::customerDisplayName;
        module.strProfilePath = QString::fromUtf8(UI_CUSTOMER_PROFILE);
        module.strStyleSeries = QStringLiteral("aprilx");
        module.centerView = &parts->centerView;
        module.listWidgetFactoriesBind.append({ QStringLiteral("aprilx.qml"), &parts->qmlPanels });
        module.cmdCatalog = &parts->commands;
        module.cmdInvoker = &parts->commands;
        module.cmdState = &parts->commands;
        module.cmdProfileRegistrar = &parts->commands;
        module.runtimeBinding = static_cast<AA::IRuntimeBinding*>(parts);
        module.listDlgFactoriesBind.append(
            { QString::fromLatin1(AA::about::kAboutDlgId), &parts->aboutDialog });
#if APRILX_WITH_CAD_APPLICATION
        module.afterBootstrap = &AprilXAfterBootstrap;
        module.onApplicationShutdown = &AprilXShutdown;
#endif

        {
            QFile profileFile(module.strProfilePath);
            if (profileFile.open(QIODevice::ReadOnly))
                parts->commands.addCommandsFromProfile(profileFile.readAll());
        }

        return module;
    }
}  // namespace AA
