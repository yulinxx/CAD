#include "ProductStartup.h"

#include <QCoreApplication>
#include <QDir>
#include <QString>

#include <string>

#include "AppPathManager.h"
#include "Common/AppInitializer.h"
#include "Common/CrashHandlerBootstrap.h"
#include "Composition/ApplicationCompositionRoot.h"
#include "Log/AprLogger.h"
#include "Platform/MacMenuCleanup.h"
#include "UI/Settings/SettingsService.h"
#include "Ut/BundleResources.h"
#include "Ut/FileUtils.h"
#include "VersionInfo.h"

namespace
{
    bool g_quitHookInstalled = false;

    void installQuitHook()
    {
        if (g_quitHookInstalled)
            return;
        QCoreApplication* app = QCoreApplication::instance();
        if (!app)
            return;

        g_quitHookInstalled = true;
        QObject::connect(app, &QCoreApplication::aboutToQuit, app, []() {
            auto* root = ApplicationCompositionRoot::instance();
            if (!root || !root->isBuilt())
                return;
            if (auto* settings = root->settingsService())
                settings->saveCurrentCommonSettings();
            root->saveCurrentWorkbenchSettings();
        });
    }
}  // namespace

int productPostAppInit(int argc, char** argv)
{
    Q_UNUSED(argc);
    Q_UNUSED(argv);

    Ut::BundleResources::initialize();

    const QString appRoot =
        QString::fromUtf8(Ut::FileUtils::pathToUtf8(AppPathManager::appRootDir()).c_str());
    if (!appRoot.isEmpty())
        QDir::setCurrent(appRoot);

    AppInitializer::initialize();

#ifdef BUILD_CRASHHANDLER
    if (qEnvironmentVariableIntValue("APR_DISABLE_CRASH_HANDLER") != 0)
    {
        APR_DEBUG("[ProductStartup] CrashHandler disabled via env");
    }
    else if (!CrashHandlerBootstrap::initialize(
                 QCoreApplication::applicationName().isEmpty()
                     ? MainApp::appName()
                     : QCoreApplication::applicationName().toStdString(),
                 QString::fromStdString(MainApp::appVersion()).toStdString()))
    {
        APR_WARN("[ProductStartup] CrashHandler initialization failed, continuing without crash capture");
    }
#else
    APR_DEBUG("[ProductStartup] CrashHandler not compiled in (BUILD_CRASHHANDLER=OFF)");
#endif

    // 许可闸门由客户在事件循环启动后触发（见 main.cpp 的 QTimer::singleShot 说明）。

    return 0;
}

void productAfterBootstrap()
{
    installQuitHook();

    // 原生菜单栏由 UiShell 构建后，Qt 只把 QIcon 同步到 NSMenuItem.image；
    // macOS 27+ 默认隐藏该图片，生产客户必须在这里补回，否则菜单没有图标。
    ensureMacMenuImagesVisible();
}

void productShutdown()
{
#ifdef BUILD_CRASHHANDLER
    CrashHandlerBootstrap::shutdown();
#endif
    AppInitializer::shutdown();
}
