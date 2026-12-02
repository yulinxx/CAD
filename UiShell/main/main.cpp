#include <QApplication>
#include <QCoreApplication>
#include <QTimer>

#include "Launcher/AppBootstrap.h"
#include "Window/MainWindow.h"

#ifdef APR_PRODUCT_STARTUP
    #include "AppPathManager.h"
    #include "Runtime/LicensingBootstrap.h"
    #include "Startup/AprilShellStartup.h"
#endif

int main(int argc, char** argv)
{
#ifdef APR_PRODUCT_STARTUP
    aprilShellPreAppInit(argc, argv);
#endif

#if QT_VERSION < QT_VERSION_CHECK(6, 5, 0)
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif

    QApplication app(argc, argv);
    app.setAttribute(Qt::AA_DontShowIconsInMenus, false);

    // 组织名 + 应用名决定 QSettings 的存放位置（Windows：HKCU\Software\<产品名>\<产品名>）。
    // UI_CUSTOMER_NAME 在各客户 preset 下自动注入，换客户代号不共享用户配置。
    QApplication::setOrganizationName(QStringLiteral(UI_CUSTOMER_NAME));
    QApplication::setApplicationName(QStringLiteral(UI_CUSTOMER_NAME));
    QApplication::setApplicationVersion(QStringLiteral(UI_APP_VERSION));

#ifdef APR_PRODUCT_STARTUP
    int smokeExitMs = 0;
    const int cliExit = aprilShellHandleCliFlags(argc, argv, &smokeExitMs);
    if (cliExit >= 0)
        return cliExit;

    // aprilShellPostAppInit 负责 BundleResources / AppInitializer / CrashHandler
    // 等基础初始化（必须同步、必须在 QApplication 之后）。
    // 其中的 runGate 是启动早期对话框逻辑——它在 app.exec() 之前同步执行会导致
    // macOS 上 QDialog::exec() 不真正创建 NSWindow（Dock 闪但窗口不出来），
    // 所以挪到 QTimer::singleShot 里，等主事件循环已启动、NSApp finishLaunching
    // 后再弹。
    const int startupExit = aprilShellPostAppInit(argc, argv);
    if (startupExit != 0)
        return startupExit;
#endif

    MainWindow window(QStringLiteral("MainWindow/" UI_CUSTOMER_NAME));
    AppBootstrap bootstrap;
    const int exitCode = bootstrap.start(&window);
    if (exitCode != 0)
        return exitCode;

#ifdef APR_PRODUCT_STARTUP
    aprilShellAfterBootstrap();
    if (smokeExitMs > 0)
        QTimer::singleShot(smokeExitMs, &app, &QCoreApplication::quit);

    // === 启动早期许可证闸门 ===
    // 在主事件循环已启动、至少一个事件被处理后再弹对话框：
    // QDialog::exec() 会启动嵌套事件循环，在 NSApp finishLaunching 之后
    // 才能真正创建 NSWindow；否则 Dock 闪但窗口永远不出来。
    // 选择在主窗口 show() 之后调——此时有了 parent 级别的窗口上下文。
    QTimer::singleShot(0, []() {
        const int rc = LicensingBootstrap::runGate(AppPathManager::configDir());
        if (rc != 0)
            QApplication::exit(rc);
    });
#endif

    window.restoreWindowState();

    window.show();
    const int result = app.exec();

#ifdef APR_PRODUCT_STARTUP
    aprilShellShutdown();
#endif
    return result;
}
