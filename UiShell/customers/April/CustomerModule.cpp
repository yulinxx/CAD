#include "UiShell/Contract/CustomerModule.h"

#include "UiShell/Contract/BuildFingerprint.h"
#include "UiShell/Contract/IRuntimeBinding.h"
#include "UiShell/Assembly/IShellRuntime.h"

#include <QCoreApplication>
#include <QFile>
#include <QApplication>
#include <QString>
#include <QTimer>

#include <memory>

// April 只注册共享默认关于框工厂；非本客户的对话框仅存在于测试夹具。
#include "UiDialogs/AboutDialogs.h"

#include "UiCad/ProductInfo.h"
#include "UiCad/Runtime.h"
#include "UiCad/Services.h"
#include "UiCad/Client/PanelServices.h"

#include "panels/PanelFactory.h"
#include "commands/Commands.h"
#include "commands/OperationCommandSink.h"
#include "CompositionRoot.h"
#include "AprilIdentity.h"

// P1 WP2：客户侧接线统一走 UiCad 的标准客户端适配（UiCad/src/Client）。
#include "UiCad/Client/SceneTreeBinding.h"
#include "UiCad/Client/FileDropHandler.h"
#include "UiCad/Client/CommandStateBridge.h"
#include "ports/CommandStateBridgeRuntime.h"
#include "../common/CadFileDropHandlerAdapter.h"
#include "UiCad/Client/EmergencyStopShellBinding.h"
#include "UiCad/ArrayAlgorithm.h"

#include "UiCad/Ports/ICadViewport.h"
#include "UiDialogs/SchemaParameterDialog.h"
#include "UiCad/ProductStartup.h"
#include "AppPathManager.h"
#include "Runtime/LicensingBootstrap.h"
#include "Ut/FileUtils.h"

// 静态链接时 qrc 资源对象需要显式引用一次，否则可能被链接器丢弃。
static void UiInitAprilResources()
{
    Q_INIT_RESOURCE(UiAprilProfile);  // 内嵌 profile（ui.json），见 cmake/UiCustomerProfile.cmake
}

namespace Apr
{
    namespace
    {

        // 本客户的全部部件：一个堆对象，CustomerModule 里的指针都指向它的成员。
        class ModuleParts final : public AA::IApiObject, public AA::IRuntimeBinding
        {
        public:
            // 【声明顺序约束】Runtime 必须比视图与面板晚析构（成员按声明逆序析构）。
            std::unique_ptr<CadUi::Runtime> cadRuntime;
            CompositionRootWiring wiring;
            CenterView centerView;
            PanelFactory panels;
            Commands commands;
            OperationCommandSink commandSink;
            AA::about::AboutDialogFactory aboutDialog;

            CadUi::FileDropHandler fileDropHandler;
            UiShellCommon::CadFileDropHandlerAdapter dropAdapter{fileDropHandler};  // 外壳 drop 路由器的契约适配
            CadUi::SceneTreeBinding sceneTree;

            // 面板窄接口适配器：由 UiCad 标准工厂创建，寿命随 ModuleParts。
            std::unique_ptr<CadUi::IPropertyPanel> propertyPanel;
            std::unique_ptr<CadUi::ILayerPanel> layerPanel;
            std::unique_ptr<CadUi::ISelectionPanel> selectionPanel;

            // 阵列算法纵切片：自包含装配，命令 hook 接到 Commands。
            std::unique_ptr<CadUi::ArrayAlgorithmRegistration> arrayAlgorithm;

            // 急停浮层挂在 UiShell 宿主窗口上。
            std::unique_ptr<CadUi::EmergencyStopShellBinding> emergencyStop;

            // 编辑状态 → 命令启用态。
            std::unique_ptr<CadUi::CommandStateBridge> commandStateBridge;

            bool arrayCommandActive = false;

            // 回调先检查这个令牌，避免访问已销毁的 ModuleParts。
            std::shared_ptr<bool> alive = std::make_shared<bool>(true);
            AA::IShellRuntime* runtime = nullptr;
            AA::IShellRuntime* dropRegisteredWith = nullptr;  // dropAdapter 已注册的宿主

            ~ModuleParts() override
            {
                *alive = false;
            }

            void destroy() override
            {
                delete this;  // 在客户库内释放，不跨 CRT
            }

            void bindRuntime(AA::IShellRuntime* shellRuntime) override
            {
                runtime = shellRuntime;
                commandSink.setShellRuntime(shellRuntime);
                if (cadRuntime)
                    cadRuntime->setShellHost(shellRuntime);
                if (shellRuntime)
                {
                    if (!commandStateBridge)
                        commandStateBridge = std::make_unique<CadUi::CommandStateBridge>();
                    if (wiring.services)
                        commandStateBridge->attach(Apr::makeRefreshCommandsCallback(shellRuntime), *wiring.services);
                    if (wiring.services)
                        sceneTree.attach(*wiring.services, shellRuntime);
                    if (wiring.services && arrayAlgorithm && !arrayCommandActive)
                    {
                        QWidget* dialogParent = shellRuntime->overlayHost();
                        if (arrayAlgorithm->attach(*wiring.services, shellRuntime, dialogParent))
                        {
                            CadUi::ArrayAlgorithmRegistration* algorithm = arrayAlgorithm.get();
                            commands.setArrayHook([algorithm](const QString& commandId, const QVariantMap& params) {
                                return algorithm->dispatch(commandId, params);
                            });
                            arrayCommandActive = true;
                        }
                    }
                    bindEmergencyStop(shellRuntime);
                    centerView.setViewportKind(centerView.kind());
                    registerDropHandler(shellRuntime);
                }
                else
                {
                    unregisterDropHandler();
                    if (commandStateBridge)
                        commandStateBridge->detach();
                    sceneTree.detach();
                    if (emergencyStop)
                        emergencyStop->detach();
                }
            }

        private:
            void bindEmergencyStop(AA::IShellRuntime* shellRuntime)
            {
                if (!wiring.services)
                    return;
                if (!emergencyStop)
                    emergencyStop = std::make_unique<CadUi::EmergencyStopShellBinding>();
                emergencyStop->attach(shellRuntime, *wiring.services);
            }

            // 拖放 handler 注册/撤下：记录已注册的宿主，重绑时先从旧宿主撤下，避免路由器
            // 持有悬空 handler（ShellRuntime 析构也会 reset，但那是时序巧合，不当契约用）。
            void registerDropHandler(AA::IShellRuntime* shellRuntime)
            {
                if (dropRegisteredWith == shellRuntime)
                    return;
                unregisterDropHandler();
                shellRuntime->setDropHandler(&dropAdapter);
                dropRegisteredWith = shellRuntime;
            }

            void unregisterDropHandler()
            {
                if (dropRegisteredWith)
                {
                    dropRegisteredWith->setDropHandler(nullptr);
                    dropRegisteredWith = nullptr;
                }
            }
        };
    }  // namespace
}  // namespace Apr

namespace
{
    void AprilAfterBootstrap()
    {
        productAfterBootstrap();
        QTimer::singleShot(0, []() {
            const QString configDir =
                QString::fromUtf8(Ut::FileUtils::pathToUtf8(AppPathManager::configDir()).c_str());
            const int rc = LicensingBootstrap::runGate(configDir);
            if (rc != 0)
                QApplication::exit(rc);
        });
    }

    void AprilApplicationShutdown()
    {
        productShutdown();
    }
}

namespace AA
{
    const char* customerBuildFingerprint() noexcept
    {
        return UI_BUILD_FINGERPRINT;
    }

    CustomerModule createCustomerModule()
    {
        UiInitAprilResources();

        if (productPostAppInit(0, nullptr) != 0)
            return {};

        auto* parts = new Apr::ModuleParts();

        CustomerModule module;
        module.owner = parts;
        module.strId = QStringLiteral("april");
        module.strDisplayName = Apr::customerDisplayName();
        module.displayNameFn = &Apr::customerDisplayName;

        module.strProfilePath = QString::fromUtf8(UI_CUSTOMER_PROFILE);
        module.strStyleSeries = QStringLiteral("april");
        module.centerView = &parts->centerView;
        module.listWidgetFactoriesBind.append({ QStringLiteral("april.panel"), &parts->panels });
        module.cmdCatalog = &parts->commands;
        module.cmdInvoker = &parts->commands;
        module.cmdState = &parts->commands;
        module.cmdProfileRegistrar = &parts->commands;
        module.runtimeBinding = static_cast<AA::IRuntimeBinding*>(parts);
        module.afterBootstrap = &AprilAfterBootstrap;
        module.onApplicationShutdown = &AprilApplicationShutdown;

        {
            QFile profileFile(module.strProfilePath);
            if (profileFile.open(QIODevice::ReadOnly))
                parts->commands.addCommandsFromProfile(profileFile.readAll());
        }

        module.listDlgFactoriesBind.append({ QString::fromLatin1(AA::about::kAboutDlgId), &parts->aboutDialog });

        // 组合根的唯一 owner 是 CadUi::Runtime。
        parts->cadRuntime.reset(CadUi::createRuntime());
        parts->panels.setWorkbench(&parts->centerView);
        if (parts->cadRuntime)
            attachCompositionRoot(*parts->cadRuntime, parts->centerView, parts->commands, parts->wiring,
                parts->commandSink);

        CadUi::Services* services = parts->wiring.services;
        if (services)
        {
            // 算法服务/目录改由 CadUi::Services 的 algorithms() 提供。
            module.algorithmService = &services->algorithms().service();
            module.algorithmCatalog = &services->algorithms().catalog();

            // 面板窄接口适配器（全转发 Services 域接口）。
            parts->propertyPanel = CadUi::createPropertyPanelAdapter(*services);
            parts->selectionPanel = CadUi::createSelectionPanelAdapter(*services);
            parts->layerPanel = CadUi::createLayerPanelAdapter(*services);
            parts->panels.setPropertyServices(parts->propertyPanel.get());
            parts->panels.setLayerServices(parts->layerPanel.get());
            parts->panels.setSelectionServices(parts->selectionPanel.get());

            // 视口形态变化：面板/场景树/命令出口随 2D/3D 切换。
            auto alive = parts->alive;
            parts->centerView.setViewportKindCallback(
                [parts, alive](Apr::ViewportKind kind) {
                    if (!*alive || !parts->wiring.services)
                        return;
                    const bool is3D = kind == Apr::ViewportKind::ThreeD;
                    parts->wiring.services->view().setThreeD(is3D);
                    if (parts->selectionPanel)
                        parts->selectionPanel->setThreeD(is3D);
                    parts->sceneTree.setThreeD(is3D);
                    parts->panels.setThreeD(is3D);
                    parts->fileDropHandler.setCurrentWorkbenchId(is3D ? QStringLiteral("3D") : QStringLiteral("2D"));
                    parts->commandSink.setThreeD(is3D);
                });

            parts->centerView.setSelectionChangedSink([parts, alive]() {
                if (!*alive || !parts->selectionPanel)
                    return;
                parts->selectionPanel->notifySelectionChanged();
            });

            // 文件拖放导入：handler 注册给外壳的唯一 drop 过滤器（S9 收口，客户不再自己装
            // 应用级事件过滤器）；过滤器与扩展名知识都在共享/外壳侧，客户只注册契约适配器。
            parts->fileDropHandler.setServices(services);
            parts->fileDropHandler.setCurrentWorkbenchId(
                parts->centerView.kind() == Apr::ViewportKind::ThreeD ? QStringLiteral("3D") : QStringLiteral("2D"));

            // 导入后切换工作台并适配视图（延后到事件循环，避免 drop 事件中销毁视口）。
            auto pendingWorkbench = std::make_shared<QString>();
            auto runAfterImport = [parts, alive, pendingWorkbench](bool fit) {
                if (!*alive)
                    return;
                if (!pendingWorkbench->isEmpty())
                {
                    const bool want3D = *pendingWorkbench == QLatin1String("3D");
                    pendingWorkbench->clear();
                    const bool is3D = parts->centerView.kind() == Apr::ViewportKind::ThreeD;
                    if (want3D != is3D)
                    {
                        parts->commandSink.dispatch(want3D
                            ? QStringLiteral("view.switch_to_3d")
                            : QStringLiteral("view.switch_to_2d"));
                    }
                }
                if (fit)
                {
                    if (CadPorts::ICadViewport* viewport = parts->centerView.cadViewport())
                        viewport->zoomToSelection();
                }
            };
            services->files().setPostImportCallbacks(
                [alive, pendingWorkbench, runAfterImport](const QString& workbenchId) {
                    if (!*alive)
                        return;
                    *pendingWorkbench = workbenchId;
                    QTimer::singleShot(0, QCoreApplication::instance(),
                        [runAfterImport]() { runAfterImport(false); });
                },
                [alive, runAfterImport]() {
                    if (!*alive)
                        return;
                    QTimer::singleShot(0, QCoreApplication::instance(),
                        [runAfterImport]() { runAfterImport(true); });
                });

            // 阵列算法：UiCad 内自包含装配，命令 hook 接到客户命令目录。
            // attach 延迟到 bindRuntime()：此时 runtime/dialogParent 尚未就绪。
            parts->arrayAlgorithm = CadUi::createArrayAlgorithm();
        }

        return module;
    }
}  // namespace AA
