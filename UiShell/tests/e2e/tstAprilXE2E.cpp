#include <QtTest>

#include <QApplication>
#include <QMainWindow>
#include <QStackedWidget>
#include <QWidget>

#include "UiShell/Assembly/HostWindow.h"
#include "UiShell/Assembly/IShellRuntime.h"
#include "UiShell/Assembly/ShellServices.h"
#include "UiShell/Contract/CustomerModule.h"
#include "UiShell/Contract/DialogRegistry.h"
#include "UiShell/Contract/FeatureFlag.h"
#include "UiShell/Contract/IApiObject.h"
#include "UiShell/Contract/IRuntimeBinding.h"
#include "UiShell/Contract/WidgetFactory.h"

#include "UI/Render/RenderViewport2D.h"

using namespace AA;

// AprilX 真实窗口 E2E：驱动 QML 客户模块（AprilX 无 April 式的 RenderViewport2DAdapter
// 诊断口，视口按对象名 "aprilx.viewport.<documentId>" 在控件树中寻址）。
class AprilXE2ETest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void viewportWidgetsAreCreatedPerDocument();
    void toolRoutingStaysInActiveDocument();

private:
    QWidget* findViewportWidget() const;
    QList<RenderViewport2D*> viewports() const;

    std::unique_ptr<QMainWindow> m_window;
    CustomerModule m_module{};
    ApiPtr<IFeatureFlagStore> m_flags;
    ApiPtr<IWidgetFactoryRegistry> m_widgets;
    ApiPtr<IDialogFactoryRegistry> m_dialogs;
    ApiPtr<IShellRuntime> m_runtime;
};

QWidget* AprilXE2ETest::findViewportWidget() const
{
    // 页面对象名由中心视图统一为 aprilx.page.<documentId>（覆盖了内层视口名）。
    for (QWidget* widget : m_window->findChildren<QWidget*>())
    {
        if (widget->objectName().startsWith(QStringLiteral("aprilx.page.")))
            return widget;
    }
    return nullptr;
}

void AprilXE2ETest::initTestCase()
{
    const QString platform = QGuiApplication::platformName();
    if (platform == QLatin1String("offscreen") || platform == QLatin1String("minimal") || platform.isEmpty())
    {
        QFAIL("AprilX UiE2E requires a real GUI display; refusing to run with QT_QPA_PLATFORM=offscreen/minimal");
    }

    m_window = std::make_unique<QMainWindow>();
    m_window->setWindowTitle(QStringLiteral("AprilX E2E Regression"));
    AA::setHostMainWindow(m_window.get());

    m_module = AA::createCustomerModule();
    QVERIFY2(m_module.owner != nullptr, "createCustomerModule returned no owner");

    m_flags.reset(AA::createFeatureFlagStore());
    m_widgets.reset(AA::createWidgetFactoryRegistry());
    m_dialogs.reset(AA::createDialogRegistry());
    QVERIFY(m_flags && m_widgets && m_dialogs);

    for (const WidgetFactoryBinding& binding : m_module.listWidgetFactoriesBind)
    {
        if (!binding.strFactoryId.isEmpty() && binding.factory)
            m_widgets->registerFactory(binding.strFactoryId, binding.factory);
    }
    for (const DlgFactoryBinding& binding : m_module.listDlgFactoriesBind)
    {
        if (!binding.strDialogId.isEmpty() && binding.factory)
            m_dialogs->registerFactory(binding.strDialogId, binding.factory);
    }

    ShellServices services;
    services.titleBarFactory = m_module.titleBar;
    services.centerView = m_module.centerView;
    services.cmdCatalog = m_module.cmdCatalog;
    services.cmdInvoker = m_module.cmdInvoker;
    services.cmdProfileRegistrar = m_module.cmdProfileRegistrar;
    services.cmdState = m_module.cmdState;
    services.strStyleSeries = m_module.strStyleSeries;
    services.featureFlags = m_flags.get();
    services.widgetReg = m_widgets.get();
    services.dlgReg = m_dialogs.get();
    services.dialogBindings = m_module.listDialogBind;

    m_runtime = ApiPtr<IShellRuntime>(AA::createShellRuntime(services));
    QVERIFY(m_runtime);
    if (m_module.runtimeBinding)
        m_module.runtimeBinding->bindRuntime(m_runtime.get());

    m_window->resize(1200, 800);
    QVERIFY2(m_runtime->loadFromFile(m_module.strProfilePath),
        qPrintable(QStringLiteral("profile load failed: %1").arg(m_runtime->lastError())));
    QVERIFY(m_runtime->attachWindow(m_window.get()));

    m_window->show();
    QVERIFY(QTest::qWaitFor([this]() {
        return m_window->isVisible() && m_window->windowHandle() != nullptr
            && m_window->windowHandle()->isExposed();
    }, 10000));
}

void AprilXE2ETest::viewportWidgetsAreCreatedPerDocument()
{
    QWidget* viewport = nullptr;
    QTRY_VERIFY_WITH_TIMEOUT((viewport = findViewportWidget()) != nullptr, 10000);
    // 真实渲染视口，而不是 ViewportPlaceholder 占位面（占位面是 QQuickWidget）。
    QVERIFY2(dynamic_cast<RenderViewport2D*>(viewport) != nullptr,
        "initial document page must host a real RenderViewport2D");
    QVERIFY(viewport->isVisible());
    QVERIFY(viewport->width() > 100);
}

QList<RenderViewport2D*> AprilXE2ETest::viewports() const
{
    QList<RenderViewport2D*> out;
    for (QWidget* widget : m_window->findChildren<QWidget*>())
    {
        if (auto* viewport = dynamic_cast<RenderViewport2D*>(widget))
            out.append(viewport);
    }
    return out;
}

// 真实多视口工具路由：两个文档各一个真实视口，激活工具只落在活动文档的视口上。
void AprilXE2ETest::toolRoutingStaysInActiveDocument()
{
    auto* stack = m_window->findChild<QStackedWidget*>(QStringLiteral("aprilx.center.stack"));
    QVERIFY(stack);

    QAction* new2d = m_runtime->commandAction(QStringLiteral("doc.new_2d"));
    QVERIFY2(new2d != nullptr, "doc.new_2d action not found");
    QVERIFY2(new2d->isEnabled(), "doc.new_2d action is disabled");
    new2d->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(viewports().size(), 2, 10000);

    auto* active = qobject_cast<RenderViewport2D*>(stack->currentWidget());
    QVERIFY2(active != nullptr, "stack's current page must be a real 2D viewport");

    QHash<RenderViewport2D*, QString> before;
    for (RenderViewport2D* viewport : viewports())
        before.insert(viewport, viewport->activeToolName());

    QAction* lineTool = m_runtime->commandAction(QStringLiteral("tool.line"));
    QVERIFY2(lineTool != nullptr, "tool.line action not found");
    QVERIFY2(lineTool->isEnabled(), "tool.line action is disabled");
    lineTool->trigger();

    QTRY_COMPARE_WITH_TIMEOUT(active->activeToolName(), QStringLiteral("LineTool"), 5000);
    for (RenderViewport2D* viewport : viewports())
    {
        if (viewport != active)
            QCOMPARE(viewport->activeToolName(), before.value(viewport));  // 非活动视口不受影响
    }
}

void AprilXE2ETest::cleanupTestCase()
{
    if (m_window)
        m_window->close();
}

// 自动化前置：widget 形态文件对话框 + 不弹崩溃恢复对话框。
int main(int argc, char** argv)
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    qputenv("APR_DISABLE_DOCUMENT_RECOVERY", "1");
    QApplication app(argc, argv);
    AprilXE2ETest test;
    return QTest::qExec(&test, argc, argv);
}
#include "tstAprilXE2E.moc"
