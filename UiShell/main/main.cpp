#include <QApplication>
#include <QCoreApplication>
#include <QSurfaceFormat>
#include <QTimer>

#include <cstdio>
#include <cstring>

#include "Launcher/AppBootstrap.h"
#include "Window/MainWindow.h"

namespace
{
    // 版本和帮助必须在 QApplication、OpenGL、许可及数据库初始化之前处理。
    bool handleEarlyCommandLine(int argc, char** argv)
    {
        bool showHelp = false;
        for (int i = 1; i < argc; ++i)
        {
            if (std::strcmp(argv[i], "--version") == 0)
            {
                std::printf("%s %s\n", UI_CUSTOMER_NAME, UI_APP_VERSION);
                return true;
            }
            if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0)
                showHelp = true;
        }

        if (showHelp)
        {
            std::printf(
                "Usage: %s [options]\n"
                "\n"
                "Options:\n"
                "  --version                 Show application version and exit\n"
                "  --help, -h                Show this help and exit\n"
                "  --smoke-exit-ms=<ms>      Close the main window after the specified delay\n",
                UI_CUSTOMER_NAME);
            return true;
        }
        return false;
    }

    void configureQtRuntime()
    {
        QSurfaceFormat format;
#ifdef Q_OS_MACOS
        format.setVersion(4, 1);
#else
        format.setVersion(4, 6);
#endif
        format.setProfile(QSurfaceFormat::CoreProfile);
        format.setDepthBufferSize(24);
        format.setStencilBufferSize(8);
        format.setSamples(0);
        format.setSwapInterval(1);
        format.setRenderableType(QSurfaceFormat::OpenGL);
        QSurfaceFormat::setDefaultFormat(format);
    }

    int smokeExitDelay()
    {
        const QString prefix = QStringLiteral("--smoke-exit-ms=");
        for (const QString& arg : QCoreApplication::arguments())
        {
            if (!arg.startsWith(prefix))
                continue;
            bool ok = false;
            const int value = arg.mid(prefix.size()).toInt(&ok);
            return ok && value > 0 && value <= 600000 ? value : 0;
        }
        return 0;
    }
}

int main(int argc, char** argv)
{
    if (handleEarlyCommandLine(argc, argv))
        return 0;

    configureQtRuntime();

#if QT_VERSION < QT_VERSION_CHECK(6, 5, 0)
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif

    QApplication app(argc, argv);
    app.setAttribute(Qt::AA_DontShowIconsInMenus, false);

    // 宿主只负责通用应用元数据；客户模块自行提供产品启动、许可和持久化策略。
    QApplication::setOrganizationName(QStringLiteral(UI_CUSTOMER_NAME));
    QApplication::setApplicationName(QStringLiteral(UI_CUSTOMER_NAME));
    QApplication::setApplicationVersion(QStringLiteral(UI_APP_VERSION));

    MainWindow window(QStringLiteral("MainWindow/" UI_CUSTOMER_NAME));
    AppBootstrap bootstrap;
    const int exitCode = bootstrap.start(&window);
    if (exitCode != 0)
        return exitCode;

    const int smokeExitMs = smokeExitDelay();
    if (smokeExitMs > 0)
        QTimer::singleShot(smokeExitMs, &app, &QCoreApplication::quit);

    window.restoreWindowState();
    window.show();
    return app.exec();
}
