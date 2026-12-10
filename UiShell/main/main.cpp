#include <QApplication>
#include <QCoreApplication>
#include <QSurfaceFormat>
#include <QTimer>

#include "Launcher/AppBootstrap.h"
#include "Window/MainWindow.h"

namespace
{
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
