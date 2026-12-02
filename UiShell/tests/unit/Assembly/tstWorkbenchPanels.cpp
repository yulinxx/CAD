#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QWidget>

#include "TestHelpers.h"
#include "UiShell/Assembly/IRegionContainer.h"
#include "UiShell/Assembly/IShellRuntime.h"
#include "UiShell/Assembly/ShellServices.h"

using namespace AA;

namespace
{
    // 2D 专属 / 3D 专属 / 公共面板各一：验证切换只改变可见性且不残留。
    QByteArray workbenchProfileJson()
    {
        const QJsonArray regions{
            QJsonObject{ { QStringLiteral("id"), QStringLiteral("left") },
                { QStringLiteral("type"), QStringLiteral("LeftDock") },
                { QStringLiteral("order"), 20 } },
            QJsonObject{ { QStringLiteral("id"), QStringLiteral("center") },
                { QStringLiteral("type"), QStringLiteral("CenterView") },
                { QStringLiteral("order"), 30 } },
            QJsonObject{ { QStringLiteral("id"), QStringLiteral("right") },
                { QStringLiteral("type"), QStringLiteral("RightDock") },
                { QStringLiteral("order"), 40 } }
        };

        const QJsonArray panels{
            QJsonObject{ { QStringLiteral("id"), QStringLiteral("shared") },
                { QStringLiteral("factory"), QStringLiteral("test.panel") },
                { QStringLiteral("area"), QStringLiteral("left.main") } },
            QJsonObject{ { QStringLiteral("id"), QStringLiteral("twoOnly") },
                { QStringLiteral("factory"), QStringLiteral("test.panel") },
                { QStringLiteral("area"), QStringLiteral("left.main") },
                { QStringLiteral("workbenches"), QJsonArray{ QStringLiteral("2D") } } },
            QJsonObject{ { QStringLiteral("id"), QStringLiteral("threeOnly") },
                { QStringLiteral("factory"), QStringLiteral("test.panel") },
                { QStringLiteral("area"), QStringLiteral("right.main") },
                { QStringLiteral("workbenches"), QJsonArray{ QStringLiteral("3D") } } }
        };

        return test::makeProfileJson(QStringLiteral("workbench.panels"), regions,
            QJsonObject(), QJsonArray(), panels);
    }

    QWidget* panelWidget(IShellRuntime* runtime, const QString& panelId)
    {
        IRegionContainer* container = runtime->regionContainerForPanel(panelId);
        return container ? container->panelWidget(panelId) : nullptr;
    }
}  // namespace

class WorkbenchPanelsTest : public QObject
{
    Q_OBJECT

private slots:
    void panelsFollowActiveWorkbench();
    void switchingBackRestoresSameWidgets();
};

// 工作台切换按 profile 过滤面板：2D 面板在 3D 隐藏、3D 面板在 2D 隐藏，切回后恢复。
void WorkbenchPanelsTest::panelsFollowActiveWorkbench()
{
    test::FakeWidgetFactory factory;
    test::FakeWidgetFactoryRegistry registry;
    registry.registerFactory(QStringLiteral("test.panel"), &factory);
    test::FakeCenterViewProvider center;

    ShellServices services;
    services.widgetReg = &registry;
    services.centerView = &center;

    ApiPtr<IShellRuntime> runtime = test::buildRuntime(workbenchProfileJson(), services);
    QVERIFY(runtime);
    QVERIFY2(runtime->lastError().isEmpty(), qPrintable(runtime->lastError()));

    QWidget* shell = runtime->shell();
    QVERIFY(shell);

    QWidget* shared = panelWidget(runtime.get(), QStringLiteral("shared"));
    QWidget* twoOnly = panelWidget(runtime.get(), QStringLiteral("twoOnly"));
    QWidget* threeOnly = panelWidget(runtime.get(), QStringLiteral("threeOnly"));
    QVERIFY(shared && twoOnly && threeOnly);

    // 尚未确定工作台：不做过滤，全部按默认可见性显示。
    QVERIFY(shared->isVisibleTo(shell));
    QVERIFY(twoOnly->isVisibleTo(shell));
    QVERIFY(threeOnly->isVisibleTo(shell));

    runtime->setActiveWorkbenchId(QStringLiteral("2D"));
    QVERIFY(shared->isVisibleTo(shell));
    QVERIFY(twoOnly->isVisibleTo(shell));
    QVERIFY(!threeOnly->isVisibleTo(shell));

    runtime->setActiveWorkbenchId(QStringLiteral("3D"));
    QVERIFY(shared->isVisibleTo(shell));
    QVERIFY(!twoOnly->isVisibleTo(shell));
    QVERIFY(threeOnly->isVisibleTo(shell));

    runtime->setActiveWorkbenchId(QStringLiteral("2D"));
    QVERIFY(twoOnly->isVisibleTo(shell));
    QVERIFY(!threeOnly->isVisibleTo(shell));
}

// 切换不重建面板控件树：同一面板指针在来回切换后保持不变，切回时恢复可见。
void WorkbenchPanelsTest::switchingBackRestoresSameWidgets()
{
    test::FakeWidgetFactory factory;
    test::FakeWidgetFactoryRegistry registry;
    registry.registerFactory(QStringLiteral("test.panel"), &factory);
    test::FakeCenterViewProvider center;

    ShellServices services;
    services.widgetReg = &registry;
    services.centerView = &center;

    ApiPtr<IShellRuntime> runtime = test::buildRuntime(workbenchProfileJson(), services);
    QVERIFY(runtime);
    QVERIFY2(runtime->lastError().isEmpty(), qPrintable(runtime->lastError()));

    QWidget* shell = runtime->shell();
    QPointer<QWidget> twoOnly = panelWidget(runtime.get(), QStringLiteral("twoOnly"));
    QVERIFY(twoOnly);

    runtime->setActiveWorkbenchId(QStringLiteral("3D"));
    QVERIFY(twoOnly);
    QVERIFY(!twoOnly->isVisibleTo(shell));

    runtime->setActiveWorkbenchId(QStringLiteral("2D"));
    QVERIFY(twoOnly);
    QCOMPARE(panelWidget(runtime.get(), QStringLiteral("twoOnly")), twoOnly.data());
    QCOMPARE(runtime->shell(), shell);
    QVERIFY(twoOnly->isVisibleTo(shell));
}

QTEST_MAIN(WorkbenchPanelsTest)

#include "tstWorkbenchPanels.moc"
