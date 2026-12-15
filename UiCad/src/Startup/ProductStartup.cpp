#include "ProductStartup.h"

#include <QCoreApplication>
#include <QDir>
#include <QString>

#include <string>

#include "AppPathManager.h"
#include "Common/AppInitializer.h"
#include "Common/CrashHandlerBootstrap.h"
#include "Log/AprLogger.h"
#include "Platform/MacMenuCleanup.h"
#include "Ut/BundleResources.h"
#include "Ut/FileUtils.h"
#include "VersionInfo.h"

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
    // 退出保存由 CadUi::Runtime::shutdown() 在组合根销毁前完成。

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
