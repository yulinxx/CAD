#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QSizePolicy>
#include <QWidget>

#include "TestHelpers.h"
#include "UiShell/Assembly/IRegionContainer.h"
#include "UiShell/Assembly/IShellRuntime.h"
#include "UiShell/Assembly/ShellServices.h"
#include "UiShell/Contract/WidgetFactory.h"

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

    // 按 panelId 控制 sizePolicy：toolbar 是垂直不拉伸的小控件（模拟左侧工具栏），
    // scene 是垂直拉伸控件（模拟场景树）。其余交给默认 Preferred。
    class PolicyWidgetFactory : public IWidgetFactory
    {
    public:
        QWidget* create(const PanelCreateRequest& info) override
        {
            auto* w = new QWidget(info.parent);
            w->setObjectName(QStringLiteral("panel:") + info.strPanelId);
            if (info.strPanelId == QLatin1String("toolbar"))
            {
                w->setFixedHeight(40);
                w->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
            }
            else if (info.strPanelId == QLatin1String("scene"))
            {
                w->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
            }
            return w;
        }
    };

    // 水平 area 的 profile：两个面板并排，模拟 2D 左侧「工具栏 + 场景树」。
    QByteArray horizontalAreaProfileJson()
    {
        const QJsonArray regions{
            QJsonObject{ { QStringLiteral("id"), QStringLiteral("left") },
                { QStringLiteral("type"), QStringLiteral("LeftDock") },
                { QStringLiteral("order"), 20 },
                { QStringLiteral("areas"),
                    QJsonArray{ QJsonObject{ { QStringLiteral("id"), QStringLiteral("left.main") },
                        { QStringLiteral("orientation"), QStringLiteral("horizontal") } } } } }
        };

        const QJsonArray panels{
            QJsonObject{ { QStringLiteral("id"), QStringLiteral("toolbar") },
                { QStringLiteral("factory"), QStringLiteral("test.panel") },
                { QStringLiteral("area"), QStringLiteral("left.main") } },
            QJsonObject{ { QStringLiteral("id"), QStringLiteral("scene") },
                { QStringLiteral("factory"), QStringLiteral("test.panel") },
                { QStringLiteral("area"), QStringLiteral("left.main") } }
        };

        return test::makeProfileJson(QStringLiteral("panel.top.align"), regions,
            QJsonObject(), QJsonArray(), panels);
    }
}  // namespace

class WorkbenchPanelsTest : public QObject
{
    Q_OBJECT

private slots:
    void panelsFollowActiveWorkbench();
    void switchingBackRestoresSameWidgets();
    void horizontalAreaTopAlignsNonExpandingPanels();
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

// 横向 area 里垂直不拉伸的面板必须贴顶（左侧工具栏选择按钮上方不留空隙），
// 垂直 Expanding 面板仍填满区域高度（场景树占满剩余空间）。
void WorkbenchPanelsTest::horizontalAreaTopAlignsNonExpandingPanels()
{
    PolicyWidgetFactory factory;
    test::FakeWidgetFactoryRegistry registry;
    registry.registerFactory(QStringLiteral("test.panel"), &factory);
    test::FakeCenterViewProvider center;

    ShellServices services;
    services.widgetReg = &registry;
    services.centerView = &center;

    ApiPtr<IShellRuntime> runtime = test::buildRuntime(horizontalAreaProfileJson(), services);
    QVERIFY(runtime);
    QVERIFY2(runtime->lastError().isEmpty(), qPrintable(runtime->lastError()));

    QWidget* shell = runtime->shell();
    QVERIFY(shell);
    shell->show();
    shell->resize(600, 400);
    QCoreApplication::processEvents();

    QWidget* toolbar = panelWidget(runtime.get(), QStringLiteral("toolbar"));
    QWidget* scene = panelWidget(runtime.get(), QStringLiteral("scene"));
    QVERIFY(toolbar && scene);

    // 两面板挂在同一个 left.main area 下，取公共父控件作参照。
    QCOMPARE(toolbar->parentWidget(), scene->parentWidget());
    QWidget* area = toolbar->parentWidget();

    // 非 Expanding 的工具栏贴齐 area 顶部：之前 Qt 默认会把 40px 工具栏在 400px 行高里
    // 垂直居中，顶部空出约 180px，选择按钮因此不顶对齐。
    QCOMPARE(toolbar->geometry().top(), 0);

    // Expanding 面板保持填充，不能被 AlignTop 压成 sizeHint 高度。
    QVERIFY(scene->height() > toolbar->height());
    QCOMPARE(scene->geometry().top(), 0);
    QCOMPARE(scene->height(), area->height());
}

QTEST_MAIN(WorkbenchPanelsTest)

#include "tstWorkbenchPanels.moc"
