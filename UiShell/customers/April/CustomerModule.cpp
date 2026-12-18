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
#include "UiCad/Ports/CompositionPorts.h"

#include "panels/PanelFactory.h"
#include "commands/Commands.h"
#include "commands/OperationCommandSink.h"
#include "CompositionRoot.h"   // CompositionRootWiring：adapter/viewportFactory 的持有者
#include "UiCad/Ports/DefaultViewportFactory.h"
#include "UiCad/Ports/ICadViewport.h"
#include "ports/DrawToolSwitchRegistry.h"  // 左侧工具栏 → OperationBus → 视口
#include "ports/EmergencyStopShellBinding.h"  // 急停浮层 → UiShell 宿主窗口
#include "ports/CommandStateBridge.h"       // 编辑状态 → 菜单/工具栏命令启用态
#include "ports/CommandStateBridgeRuntime.h"  // 外壳运行时 → 命令态刷新回调（层隔离胶水）
#include "ports/FileDropHandler.h"          // 文件拖放导入
#include "ports/SceneTreeBinding.h"        // 场景树面板 ← 2D 场景变更流
#include "UiCad/Ports/ApplyingAlgorithmService.h"
#include "UiCad/Algorithms/Array/ArrayAlgorithmSlice.h"
#include "UiCad/Algorithms/Array/ArrayRevisionSource.h"
#include "UiCad/Algorithms/Array/ArrayCommandController.h"
#include "UiDialogs/SchemaParameterDialog.h"
#include "UiCad/ProductStartup.h"
#include "AppPathManager.h"
#include "Runtime/LicensingBootstrap.h"
#include "Ut/FileUtils.h"

// 静态链接时 qrc 资源对象需要显式引用一次，否则可能被链接器丢弃。
// Q_INIT_RESOURCE 会就地声明资源初始化函数，必须在全局命名空间里调用。
static void UiInitAprilResources()
{
    Q_INIT_RESOURCE(UiAprilProfile);  // 内嵌 profile（ui.json），见 cmake/UiCustomerProfile.cmake
}

namespace Apr
{
    namespace
    {
        // 客户显示名：固定为产品名，不翻译。
        QString customerDisplayName()
        {
            return QStringLiteral("April");
        }

        // 本客户的全部部件：一个堆对象，CustomerModule 里的指针都指向它的成员。
        // 宿主经 CustomerModule::owner 接管，在运行期销毁后调用 destroy()；不使用任何全局变量。
        class ModuleParts final : public AA::IApiObject, public AA::IRuntimeBinding
        {
        public:
            // 【声明顺序约束】Runtime/adapter/viewportFactory 必须比视图与面板晚析构：
            // 成员按声明逆序析构，所以 runtime、wiring 放在最前面。否则中心视口/属性面板
            // 销毁时会解引用已经释放的 SceneManager/OperationBus/编辑服务。
            // Runtime 拥有唯一组合根，wiring 只借用它的 Services。
            std::unique_ptr<CadUi::Runtime> cadRuntime;
            CompositionRootWiring wiring;
            // wiring 先于算法对象析构；算法服务和 applier 必须比命令拦截器更早销毁。
            std::unique_ptr<CadPorts::ApplyingAlgorithmService> algorithmService;
            AA::AlgorithmCatalog algorithmCatalog;
            std::unique_ptr<CadUi::ArrayResultApplier> arrayApplier;
            std::unique_ptr<CadUi::ArrayRevisionSource> arrayRevisionSource;
            std::unique_ptr<CadUi::ArrayCommandController> arrayController;
            bool arrayCommandActive = false;
            CenterView centerView;
            PanelFactory panels;
            Commands commands;
            OperationCommandSink commandSink;
            Apr::DrawToolSwitchRegistry toolSwitchRegistry;
            Apr::FileDropHandler fileDropHandler;
            Apr::SceneTreeBinding sceneTree;
            AA::about::AboutDialogFactory aboutDialog;

            // 急停浮层挂在 UiShell 宿主窗口上，不依赖旧 WorkbenchWindow。
            std::unique_ptr<EmergencyStopShellBinding> emergencyStop;

            // 2D/3D 编辑状态 → 命令启用态（撤销/重做、删除、成组等）。
            std::unique_ptr<CommandStateBridge> commandStateBridge;

            // 视口/视口工厂可能在客户模块销毁后仍存活（adapter 由 Qt 父控件兜底）。
            // 回调先检查这个令牌，避免访问已销毁的 ModuleParts。
            std::shared_ptr<bool> alive = std::make_shared<bool>(true);
            AA::IShellRuntime* runtime = nullptr;

            ~ModuleParts() override
            {
                *alive = false;
                // 回调捕获本客户的 workbench，必须在成员开始析构前解除。
                if (wiring.ports)
                    wiring.ports->setWorkbenchIdProvider({});
            }

            void destroy() override
            {
                delete this;  // 在客户库内释放，不跨 CRT
            }

            // 外壳运行时晚于客户模块创建：由 AppBootstrap 显式回绑，命令出口不再查全局。
            void bindRuntime(AA::IShellRuntime* shellRuntime) override
            {
                runtime = shellRuntime;
                commandSink.setShellRuntime(shellRuntime);
                // 外壳运行时可能先于客户模块销毁：解绑（nullptr）时也必须清空，
                // 否则 Runtime 会留下悬空的 shell host 指针（与 AprilX 同一约定）。
                if (cadRuntime)
                    cadRuntime->setShellHost(shellRuntime);
                if (shellRuntime)
                {
                    if (!commandStateBridge)
                        commandStateBridge = std::make_unique<CommandStateBridge>();
                    CommandStateSources sources;
                    if (wiring.ports)
                    {
                        sources.bus2D = wiring.ports->operationBus2D();
                        sources.layerBridge = wiring.ports->layerManagerBridge();
                        sources.scene2D = wiring.ports->sceneManager2D();
                    }
                    if (wiring.adapter)
                    {
                        sources.selection = wiring.adapter->selectionServices();
#if BUILD_UI3D
                        if (auto* dvf = dynamic_cast<CadPorts::DefaultViewportFactory*>(wiring.adapter->viewportFactory()))
                        {
                            sources.bus3D = dvf->services3D().operationBus();
                            sources.monitor3D = dvf->services3D().sceneMonitor();
                        }
#endif
                    }
                    commandStateBridge->attach(makeRefreshCommandsCallback(shellRuntime), sources);
                    sceneTree.attach(wiring.services, wiring.adapter.get(), shellRuntime);
                    bindEmergencyStop(shellRuntime);
                    // 通过视口形态回调统一同步工作台 id/面板/场景树；回调会设置 runtime workbench id。
                    centerView.setViewportKind(centerView.kind());
                }
                else
                {
                    if (commandStateBridge)
                        commandStateBridge->detach();
                    sceneTree.detach();
                    if (emergencyStop)
                        emergencyStop->detach();
                }
            }

        private:
            // 急停：控制器与 2D 操作总线来自组合根，浮层挂到 UiShell 宿主窗口。
            // 只做 UI 承载与接线，状态机语义仍由 EmergencyStopController 持有。
            void bindEmergencyStop(AA::IShellRuntime* shellRuntime)
            {
                if (!emergencyStop)
                    emergencyStop = std::make_unique<EmergencyStopShellBinding>();

                EmergencyStopController* safety = wiring.ports
                    ? wiring.ports->emergencyStopController() : nullptr;
                OperationBus* bus = wiring.ports ? wiring.ports->operationBus2D() : nullptr;
                emergencyStop->attach(shellRuntime, safety, bus);
            }
        };
    }  // namespace
}  // namespace Apr

namespace
{
    // 客户模块拥有产品级启动策略；UiShell/main 只知道调用时机。
    void AprilAfterBootstrap()
    {
        productAfterBootstrap();

        // 许可闸门必须在主事件循环启动后执行，避免 macOS 上 QDialog
        // 在 QApplication 创建阶段无法真正创建窗口。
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

        // 旧 Main 入口的产品初始化迁移到客户组合阶段；宿主不再 include
        // 共用 ProductStartup，不再通过 APR_PRODUCT_STARTUP 分支耦合客户。
        if (productPostAppInit(0, nullptr) != 0)
            return {};

        auto* parts = new Apr::ModuleParts();
        parts->algorithmService = std::make_unique<CadPorts::ApplyingAlgorithmService>();
        parts->algorithmCatalog.add(CadUi::createArrayAlgorithmDescriptor());

        CustomerModule module;
        module.owner = parts;
        module.strId = QStringLiteral("april");
        module.strDisplayName = Apr::customerDisplayName();
        module.displayNameFn = &Apr::customerDisplayName;

        module.strProfilePath = QString::fromUtf8(UI_CUSTOMER_PROFILE);
        module.strStyleSeries = QStringLiteral("april");
        module.centerView = &parts->centerView;
        module.listWidgetFactoriesBind.append({ QStringLiteral("april.panel"), &parts->panels });  // M4：旧 UI 界面部件
        module.cmdCatalog = &parts->commands;    // M4
        module.cmdInvoker = &parts->commands;    // M4
        module.cmdState = &parts->commands;      // M4
        module.cmdProfileRegistrar = &parts->commands;  // 外置 --profile 也能补齐菜单命令
        module.runtimeBinding = static_cast<AA::IRuntimeBinding*>(parts);
        module.algorithmService = parts->algorithmService.get();
        module.algorithmCatalog = &parts->algorithmCatalog;
        module.afterBootstrap = &AprilAfterBootstrap;
        module.onApplicationShutdown = &AprilApplicationShutdown;

        // M4：从客户自己的 ui.json 登记菜单引用的命令。AssemblyPlanner 只认目录里
        // 已有的命令，少了这一步整个 April 菜单都会被当“未知命令”过滤掉。
        // 读的是内嵌 profile（与外置部署的 ui.json 同源），读不到不会影响启动。
        {
            QFile profileFile(module.strProfilePath);
            if (profileFile.open(QIODevice::ReadOnly))
                parts->commands.addCommandsFromProfile(profileFile.readAll());
        }

        // April 只注册自有关于框工厂；不注册非本客户的对话框或命令。
        module.listDlgFactoriesBind.append({ QString::fromLatin1(AA::about::kAboutDlgId), &parts->aboutDialog });

        // 组合根的唯一 owner 是 CadUi::Runtime：客户只创建/持有 Runtime，
        // 再从它的 Services 取 CAD 能力，不再自建或查找进程级组合根。
        parts->cadRuntime.reset(CadUi::createRuntime());

        // 组合根接线：CadUi::Runtime -> Services -> viewport factory 注入
        //   + Commands::setSink(OperationCommandSink)
        // 不抛；未装配时返回 built/wired=false（见 CompositionRoot.h）。
        // 状态栏 sink 由面板工厂注册到 workbench，后续每次视口刷新都会自动带上。
        parts->panels.setWorkbench(&parts->centerView);
        if (parts->cadRuntime)
            attachCompositionRoot(*parts->cadRuntime, parts->centerView, parts->commands, parts->wiring,
                parts->commandSink, parts->toolSwitchRegistry);
        // 属性面板走窄接口：适配层从组合根产出的 PropertyModel / 编辑目标注入面板。
        // 图层面板走窄接口：色块数据源与切层/选中/移动动作由组合根适配层提供。
        // 选择模型走窄接口：属性面板订阅统一选择通知，场景树点选写回同一选择集。
        if (parts->wiring.adapter)
        {
            parts->panels.setPropertyServices(parts->wiring.adapter->propertyPanelServices());
            parts->panels.setLayerServices(parts->wiring.adapter->layerPanelServices());
            parts->panels.setSelectionServices(parts->wiring.adapter->selectionServices());

            if (auto* dvf = dynamic_cast<CadPorts::DefaultViewportFactory*>(parts->wiring.adapter->viewportFactory()))
            {
                auto alive = parts->alive;
                dvf->setContextMenuHandler2D([parts, alive](const QPoint& globalPos) {
                    if (!*alive)
                        return;
                    Apr::showRuntimeContextMenu(parts->runtime, "canvas.2d", globalPos);
                });
                dvf->setContextMenuHandler3D([parts, alive](const QPoint& globalPos) {
                    if (!*alive)
                        return;
                    Apr::showRuntimeContextMenu(parts->runtime, "canvas.3d", globalPos);
                });
            }

            // 视口形态变化：属性面板/场景树随 2D/3D 切换数据源。
            // 回调在注册时立即同步一次当前形态。
            auto alive = parts->alive;
            parts->centerView.setViewportKindCallback(
                [parts, alive](Apr::ViewportKind kind) {
                    if (!*alive)
                        return;
                    const bool is3D = kind == Apr::ViewportKind::ThreeD;
                    if (parts->wiring.adapter)
                        parts->wiring.adapter->setThreeD(is3D);
                    parts->sceneTree.setThreeD(is3D);
                    parts->panels.setThreeD(is3D);
                    parts->fileDropHandler.setCurrentWorkbenchId(is3D ? QStringLiteral("3D") : QStringLiteral("2D"));
                    parts->commandSink.setThreeD(is3D);
                    if (parts->arrayCommandActive)
                        parts->commands.arrayInterceptor().setEnabled(!is3D);
                });

            // 3D 选择由渲染控件上报；适配层再扇出给面板订阅者。
            parts->centerView.setSelectionChangedSink([parts, alive]() {
                if (!*alive)
                    return;
                if (parts->wiring.adapter)
                    parts->wiring.adapter->notifySelectionChanged();
            });
        }

        // 文件拖放导入：UiShell 主窗口没有拖放链路，这里安装应用级过滤器兜底。
        // 3D OBJ/STL/STEP 由 ImportService 按扩展名和当前 workbenchId 路由。
        if (parts->wiring.services)
        {
            parts->fileDropHandler.setServices(parts->wiring.services);
            parts->fileDropHandler.setCurrentWorkbenchId(
                parts->centerView.kind() == Apr::ViewportKind::ThreeD ? QStringLiteral("3D") : QStringLiteral("2D"));
            parts->fileDropHandler.installAppEventFilter();

            // 导入后切换到目标工作台并适配视图。导入服务在流程中同步回调，
            // 而切换会销毁当前视口控件（拖放时它正处于 drop 事件中），因此两项都延后到事件循环执行。
            // 切换与适配各自会回调一次，待切换的工作台用共享变量合并，重复执行无副作用。
            if (parts->wiring.ports)
            {
                auto alive = parts->alive;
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
                    // 视口适配：2D 无选中时回退为全图，3D 即整场景 fitAll。
                    if (fit)
                    {
                        if (CadPorts::ICadViewport* viewport = parts->centerView.cadViewport())
                            viewport->zoomToSelection();
                    }
                };

                parts->wiring.ports->setImportWorkbenchSwitchCallback(
                    [alive, pendingWorkbench, runAfterImport](const QString& workbenchId) {
                        if (!*alive)
                            return;
                        *pendingWorkbench = workbenchId;
                        QTimer::singleShot(0, QCoreApplication::instance(),
                            [runAfterImport]() { runAfterImport(false); });
                    });
                parts->wiring.ports->setImportViewportFitCallback([alive, runAfterImport]() {
                    if (!*alive)
                        return;
                    QTimer::singleShot(0, QCoreApplication::instance(),
                        [runAfterImport]() { runAfterImport(true); });
                });
            }
        }
        if (parts->wiring.ports)
        {
            SceneEditService* edit = parts->wiring.ports->sceneEditService2D();
            Eg::SceneManager* scene = edit ? edit->sceneManager() : nullptr;
            if (scene)
            {
                parts->arrayApplier = std::make_unique<CadUi::ArrayResultApplier>(edit);
                parts->arrayRevisionSource = std::make_unique<CadUi::ArrayRevisionSource>(scene);
                parts->arrayController = std::make_unique<CadUi::ArrayCommandController>(
                    parts->algorithmService.get(), scene);
                parts->algorithmService->setResultApplier(CadUi::kArrayAlgorithmId, parts->arrayApplier.get());
                parts->algorithmService->setDocumentRevisionSource(
                    CadUi::kArrayAlgorithmId, parts->arrayRevisionSource.get());
                parts->algorithmService->setCallbackGuard(QCoreApplication::instance());
                parts->arrayController->setStatusSink(QCoreApplication::instance(),
                    [parts](const QString& message, bool error) {
                        if (parts->runtime && parts->runtime->shell())
                            parts->runtime->showMessage(message);
                        Q_UNUSED(error);
                    });

                auto& interceptor = parts->commands.arrayInterceptor();
                interceptor.setDialogFactory([parts](const AA::AlgorithmDescriptor& descriptor,
                    const QJsonObject& initial, bool* accepted) {
                        UiDialogs::SchemaParameterDialog dialog(descriptor, initial,
                            parts->runtime ? parts->runtime->overlayHost() : nullptr);
                        *accepted = dialog.exec() == QDialog::Accepted;
                        return *accepted ? dialog.values() : QJsonObject();
                    });
                interceptor.setSubmit([parts](const QJsonObject& values) {
                    if (parts->arrayController)
                        parts->arrayController->submit(values);
                });
                interceptor.setErrorSink([parts](const QString& message) {
                    if (parts->runtime && parts->runtime->shell())
                        parts->runtime->showMessage(message);
                });
                interceptor.setEnabled(parts->centerView.kind() == Apr::ViewportKind::TwoD);
                parts->arrayCommandActive = true;
            }
        }

        // M3：centerView 是 Apr::CenterView（: Apr::AprilWorkbench），
        // createCenterView 返回现有 RenderViewport2D / Viewport3D；
        // 视口服务由本客户持有并注入；与 UiShell ShellServices 互转。
        // M6：命令表用 Apr::Commands 适配现有 OperationBus + UiShell 外壳命令；
        // 同时提供 ICommandCatalog / ICommandInvoker / ICommandState。
        // dispatcher 不再来自旧 WorkbenchWindow/UiWorkbench。

        return module;
    }
}  // namespace AA
