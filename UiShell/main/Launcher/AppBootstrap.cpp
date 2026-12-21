#include "Launcher/AppBootstrap.h"

#include <QMainWindow>
#include <QString>

#include <cstdio>

#include "Customer/CustomerModuleProvider.h"
#include "UiDialogs/AboutDialogs.h"
#include "UiDialogs/FileDialogs.h"
#include "i18n/TranslationSetup.h"
#include "Launcher/StartupSession.h"

#include "UiShell/Assembly/HostWindow.h"
#include "UiShell/Assembly/ShellServices.h"
#include "UiShell/Contract/BuildFingerprint.h"
#include "UiShell/Contract/CustomerModule.h"
#include "UiShell/Contract/CustomerModuleViews.h"
#include "UiShell/Contract/DialogRegistry.h"
#include "UiShell/Contract/FeatureFlag.h"
#include "UiShell/Contract/IRuntimeBinding.h"
#include "UiShell/Contract/WidgetFactory.h"

namespace
{
    // 退出码常量
    const int kExitCustomerModule = 6;  // 客户模块 Qt 运行时 / 构建指纹不匹配
    const int kExitTranslations = 5;    // 翻译服务创建失败
    const int kExitShellRuntime = 4;    // UiShell 构建指纹不匹配或运行期创建失败
    const int kExitProfile = 2;         // profile 加载失败（已弹出诊断）
    const int kExitAttach = 3;          // attachWindow 失败

    const int kDefaultWidth = 1200;
    const int kDefaultHeight = 800;
}  // namespace

AppBootstrap::AppBootstrap() = default;

AppBootstrap::~AppBootstrap()
{
    // 运行时先于客户模块销毁：先清掉客户侧缓存，避免遗留悬空指针。
    AA::ApplicationHook shutdownHook = nullptr;
    if (m_moduleProvider)
    {
        const AA::CustomerModuleViews views(m_moduleProvider->module());
        if (AA::IRuntimeBinding* binding = views.runtimeBinding())
            binding->bindRuntime(nullptr);
        shutdownHook = views.onApplicationShutdown();
    }

    // 先撤销 Shell 运行时，再销毁客户组合根，最后交给客户关闭日志/数据库。
    m_startupSession.reset();
    m_shellRT.reset();
    m_moduleProvider.reset();
    if (shutdownHook)
        shutdownHook();
}

int AppBootstrap::start(QMainWindow* window)
{
    if (!window)
        return kExitAttach;

    // 客户模块装配服务时需要主窗口指针；必须在 createCustomerModule() 之前发布，
    // 且不能跨 CRT 传 STL 对象。
    AA::setHostMainWindow(window);

    // 先加载翻译服务，再加载客户模块
    m_transSetup = std::make_unique<TranslationSetup>();
    if (!m_transSetup->create())
    {
        std::fprintf(stderr, "App: cannot create translation service\n");
        return kExitTranslations;
    }
    m_transSetup->installFromArguments();

    m_moduleProvider = std::make_unique<CustomerModuleProvider>();
    if (!m_moduleProvider->load())
    {
        const QString res = m_moduleProvider->lastError();
        if (res.isEmpty())
        {
            std::fprintf(stderr, "App: customer module rejected (Qt runtime or build fingerprint mismatch)\n");
        }
        else
        {
            std::fprintf(stderr, "App: customer module rejected: %s\n", res.toUtf8().constData());
        }
        return kExitCustomerModule;
    }

    // 指纹校验：宿主 / shell 必须同一次构建
    if (qstrcmp(AA::hostBuildFingerprint(), AA::shellBuildFingerprint()) != 0)
    {
        std::fprintf(stderr, "App: UiShell build fingerprint mismatch\n");
        return kExitShellRuntime;
    }

    // 创建 shell 提供的对象。
    m_featureFlags.reset(AA::createFeatureFlagStore());
    m_widgetReg.reset(AA::createWidgetFactoryRegistry());
    m_dlgReg.reset(AA::createDialogRegistry());

    // 框架默认对话工厂
    static AA::about::AboutDialogFactory kDefaultAbout;
    m_dlgReg->registerFactory(AA::about::kAboutDlgId, &kDefaultAbout);
    static AA::filedialog::FileDialogFactory kDefaultFileOpen;
    m_dlgReg->registerFactory(AA::filedialog::kFileOpenDlgId, &kDefaultFileOpen);

    if (!m_featureFlags || !m_widgetReg || !m_dlgReg)
    {
        std::fprintf(stderr, "App: failed to create shell registries / feature flag store\n");
        return kExitShellRuntime;
    }

    // C6：装配面只通过窄视图读取；不再直接依赖 CustomerModule 的宽结构。
    const AA::CustomerModuleViews views(m_moduleProvider->module());

    // 注册客户面板与对话框工厂。
    for (const AA::WidgetFactoryBinding& binding : views.widgetFactories())
    {
        if (!binding.strFactoryId.isEmpty() && binding.factory)
            m_widgetReg->registerFactory(binding.strFactoryId, binding.factory);
    }
    for (const AA::DlgFactoryBinding& binding : views.dialogFactories())
    {
        if (!binding.strDialogId.isEmpty() && binding.factory)
            m_dlgReg->registerFactory(binding.strDialogId, binding.factory);
    }

    // 组装 ShellServices（C6：通过窄视图读取命令/视图/算法/样式能力）
    AA::ShellServices services;
    services.titleBarFactory = views.titleBar();
    services.statusBarFactory = views.statusBar();
    services.centerView = views.centerView();
    services.algorithmService = views.algorithmService();
    services.algorithmCatalog = views.algorithmCatalog();
    services.cmdCatalog = views.commandCatalog();
    services.cmdInvoker = views.commandInvoker();
    services.cmdProfileRegistrar = views.commandProfileRegistrar();
    services.cmdState = views.commandState();
    services.strStyleSeries = views.styleSeries();
    services.featureFlags = m_featureFlags.get();
    services.widgetReg = m_widgetReg.get();
    services.dlgReg = m_dlgReg.get();
    services.dialogBindings = views.dialogBindings();
    services.text = m_transSetup->textProvider();
    services.transService = m_transSetup->service();
    services.shellListener = this;

    m_shellRT.reset(AA::createShellRuntime(services));
    if (!m_shellRT)
    {
        std::fprintf(stderr, "App: createShellRuntime returned null\n");
        return kExitShellRuntime;
    }

    // 客户模块创建早于运行时：这里显式回绑，客户命令出口不再查全局。
    if (AA::IRuntimeBinding* binding = views.runtimeBinding())
        binding->bindRuntime(m_shellRT.get());

    window->setWindowTitle(m_moduleProvider->title());
    window->resize(kDefaultWidth, kDefaultHeight);

    m_window = window;
    m_startupSession = std::make_unique<StartupSession>(m_shellRT.get());

    // 加载 ui.json
    if (!m_startupSession->loadProfile(views.profilePath()))
        return kExitProfile;

    // 接管标题栏与窗口框架
    if (!m_startupSession->attach(window))
        return kExitAttach;

    if (AA::ApplicationHook afterBootstrap = views.afterBootstrap())
        afterBootstrap();

    return 0;
}

void AppBootstrap::onLanguageChanged(const QString&)
{
    if (m_window && m_moduleProvider)
        m_window->setWindowTitle(m_moduleProvider->title());
}
