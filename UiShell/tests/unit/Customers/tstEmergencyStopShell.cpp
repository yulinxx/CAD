/**
 * @file tstEmergencyStopShell.cpp
 * @brief 急停浮层在 UiShell 宿主窗口上的承载回归（S6）。
 *
 * 覆盖：
 *  - 浮层挂载到 IShellRuntime::overlayHost()，不再依赖旧 WorkbenchWindow；
 *  - 2D/3D 切换与中央视图重建不丢浮层，急停只读态持续生效；
 *  - 宿主窗口 resize 后浮层跟随，且保持置顶、独立于被禁用的中央区；
 *  - 重启 latch 进入只读后，仍可从浮层复位。
 */

#include <QtTest/QtTest>
#include "../../../customers/_compat/CadPortsAliases.h"

#include <QApplication>
#include <QDockWidget>
#include <QMainWindow>
#include <QMenuBar>
#include <QPushButton>
#include <QToolBar>
#include <QWidget>

#include <memory>

#include "TestHelpers.h"
#include "UiShell/Assembly/IShellRuntime.h"
#include "UiShell/Assembly/ShellServices.h"

#include "UI/Safety/EmergencyStopController.h"
#include "UI/Safety/EmergencyStopFeature.h"
#include "ports/EmergencyStopOverlay.h"
#include "UI2D/Operation/OperationBus.h"
#include "ports/EmergencyStopShellBinding.h"

namespace
{
    struct ShellFixture
    {
        AA::test::FakeCenterViewProvider center;
        AA::ApiPtr<AA::IShellRuntime> runtime;
        std::unique_ptr<QMainWindow> window;

        ShellFixture()
        {
            AA::ShellServices services;
            services.centerView = &center;

            runtime = AA::test::buildRuntime(AA::test::minimalProfileJson(QStringLiteral("estop")),
                services);
            window = std::make_unique<QMainWindow>();
            if (runtime)
                runtime->attachWindow(window.get());

            auto* toolBar = window->addToolBar(QStringLiteral("test"));
            toolBar->setObjectName(QStringLiteral("emergencyTestToolBar"));
            auto* dock = new QDockWidget(QStringLiteral("test"), window.get());
            dock->setObjectName(QStringLiteral("emergencyTestDock"));
            window->addDockWidget(Qt::LeftDockWidgetArea, dock);

            window->resize(800, 600);
            window->show();
        }
    };

    void bindReadOnly(AA::IShellRuntime* runtime, EmergencyStopController& controller)
    {
        QObject::connect(&controller, &EmergencyStopController::stateChanged, &controller,
            [runtime, &controller]() {
                runtime->setSafetyReadOnly(controller.isReadOnly());
            });
        runtime->setSafetyReadOnly(controller.isReadOnly());
    }
}  // namespace

class EmergencyStopShellTest final : public QObject
{
    Q_OBJECT

private slots:
    void switchWorkbenchesKeepsOverlayAndReadOnly();
    void overlayFollowsResizeAndStaysOnTop();
    void latchedRestartIsResettableFromShellOverlay();
    void overlayAttachesWhenWindowComesOnline();
    void readOnlyDoesNotCreateEmptyWindowMenuBar();
};

void EmergencyStopShellTest::switchWorkbenchesKeepsOverlayAndReadOnly()
{
    ShellFixture fixture;
    QVERIFY(fixture.runtime);
    QVERIFY2(fixture.runtime->lastError().isEmpty(), qPrintable(fixture.runtime->lastError()));
    QCOMPARE(fixture.runtime->overlayHost(), static_cast<QWidget*>(fixture.window.get()));

    EmergencyStopController controller([]() { return false; }, [](bool) {});
    bindReadOnly(fixture.runtime.get(), controller);

    int emergencyRequests = 0;
    int startRequests = 0;
    Apr::EmergencyStopOverlay overlay(&controller,
        [&emergencyRequests]() { ++emergencyRequests; },
        [&startRequests]() { ++startRequests; });
    overlay.attachToWindow(fixture.runtime->overlayHost());

    QVERIFY(!overlay.isVisible());
    QVERIFY(fixture.window->centralWidget()->isEnabled());

    overlay.emergencyButton()->click();
    QCOMPARE(emergencyRequests, 1);
    QVERIFY(controller.isReadOnly());
    QTRY_VERIFY(overlay.isVisible());
    QVERIFY(!fixture.window->centralWidget()->isEnabled());
    QVERIFY(!fixture.window->findChild<QToolBar*>(QStringLiteral("emergencyTestToolBar"))->isEnabled());
    QVERIFY(!fixture.window->findChild<QDockWidget*>(QStringLiteral("emergencyTestDock"))->isEnabled());

    // 切换工作台并重建中央视图：浮层与只读态都不能丢。
    for (const QString& workbench : { QStringLiteral("3D"), QStringLiteral("2D") })
    {
        fixture.runtime->setActiveWorkbenchId(workbench);
        fixture.runtime->refreshCenterView();
        QCoreApplication::processEvents();

        QVERIFY2(overlay.isVisible(), qPrintable(QStringLiteral("overlay lost after switching to %1").arg(workbench)));
        QVERIFY(!fixture.window->centralWidget()->isEnabled());
        QVERIFY(overlay.isEnabled());
    }

    QVERIFY(controller.confirmReset());
    QVERIFY(!controller.isReadOnly());
    QVERIFY(fixture.window->centralWidget()->isEnabled());
    // ResetConfirmed 仍属急停流程：浮层保留 Start Processing，不能提前消失。
    QVERIFY(overlay.isVisible());
}

void EmergencyStopShellTest::overlayFollowsResizeAndStaysOnTop()
{
    ShellFixture fixture;
    QVERIFY(fixture.runtime);
    QVERIFY(fixture.runtime->overlayHost());

    EmergencyStopController controller([]() { return false; }, [](bool) {});
    bindReadOnly(fixture.runtime.get(), controller);

    Apr::EmergencyStopOverlay overlay(&controller, []() {}, []() {});
    overlay.attachToWindow(fixture.runtime->overlayHost());

    controller.triggerEmergencyStop();
    QTRY_VERIFY(overlay.isVisible());

    // 独立置顶窗口：不挂在被只读禁用的中央区下面。
    QVERIFY(overlay.isWindow());
    QVERIFY(overlay.windowFlags().testFlag(Qt::WindowStaysOnTopHint));
    QCOMPARE(overlay.parentWidget(), nullptr);

    const int xBefore = overlay.x();
    fixture.window->resize(1200, 800);
    fixture.window->move(fixture.window->x() + 40, fixture.window->y() + 20);
    QCoreApplication::processEvents();

    // 浮层随宿主右边缘移动，且保持在宿主范围附近。
    QTRY_VERIFY(overlay.x() > xBefore);
    QVERIFY(overlay.geometry().right() <= fixture.window->frameGeometry().right());
    QVERIFY(overlay.isVisible());
}

void EmergencyStopShellTest::latchedRestartIsResettableFromShellOverlay()
{
    ShellFixture fixture;
    QVERIFY(fixture.runtime);
    QVERIFY(fixture.runtime->overlayHost());

    bool latched = true;
    bool saved = false;
    EmergencyStopController controller(
        [&latched]() { return latched; },
        [&saved, &latched](bool value) { saved = true; latched = value; });
    QCOMPARE(controller.state(), EmergencyStopController::State::EmergencyStopped);
    QVERIFY(controller.isReadOnly());
    bindReadOnly(fixture.runtime.get(), controller);
    QVERIFY(!fixture.window->centralWidget()->isEnabled());

    Apr::EmergencyStopOverlay overlay(&controller, []() {}, []() {});
    overlay.attachToWindow(fixture.runtime->overlayHost());

    QTRY_VERIFY(overlay.isVisible());
    QVERIFY(overlay.confirmResetButton()->isEnabled());
    overlay.confirmResetButton()->click();

    QVERIFY(!controller.isReadOnly());
    QVERIFY(saved);
    QVERIFY(!latched);
    QVERIFY(fixture.window->centralWidget()->isEnabled());
    // 复位确认后进入 ResetConfirmed，浮层保留独立开光入口。
    QVERIFY(overlay.isVisible());
    QVERIFY(overlay.startLaserButton()->isEnabled());
}

void EmergencyStopShellTest::overlayAttachesWhenWindowComesOnline()
{
    AA::test::FakeCenterViewProvider center;
    AA::ShellServices services;
    services.centerView = &center;
    AA::ApiPtr<AA::IShellRuntime> runtime =
        AA::test::buildRuntime(AA::test::minimalProfileJson(QStringLiteral("estop")), services);
    QVERIFY(runtime);

    EmergencyStopController controller([]() { return false; }, [](bool) {});
    OperationBus bus;

    Apr::EmergencyStopShellBinding binding;
    binding.attach(runtime.get(), &controller, &bus);
    QVERIFY(binding.overlay() != nullptr);
    // 生产顺序：bindRuntime() 先于 attachWindow()，此时还没有宿主窗口。
    QVERIFY(runtime->overlayHost() == nullptr);

    controller.triggerEmergencyStop();
    QVERIFY(controller.isReadOnly());

    auto window = std::make_unique<QMainWindow>();
    window->resize(640, 480);
    window->show();
    QVERIFY(runtime->attachWindow(window.get()));

    // 宿主窗口就绪后延迟挂载，浮层与只读态都必须补上。
    QTRY_VERIFY(binding.overlay()->isVisible());
    QVERIFY(!window->centralWidget()->isEnabled());

    binding.detach();
}

// QMainWindow::menuBar() 会惰性创建一条空菜单栏；macOS 上这条空菜单栏会顶掉
// shell 建好的原生菜单栏，导致业务菜单全部消失。只读态切换必须只操作已存在的
// 菜单栏，不能顺手创建一条新的。
void EmergencyStopShellTest::readOnlyDoesNotCreateEmptyWindowMenuBar()
{
    ShellFixture fixture;
    QVERIFY(fixture.runtime);
    QCOMPARE(fixture.window->findChildren<QMenuBar*>().size(), 0);

    fixture.runtime->setSafetyReadOnly(true);
    QCOMPARE(fixture.window->findChildren<QMenuBar*>().size(), 0);
    QVERIFY(!fixture.window->centralWidget()->isEnabled());

    fixture.runtime->setSafetyReadOnly(false);
    QCOMPARE(fixture.window->findChildren<QMenuBar*>().size(), 0);
    QVERIFY(fixture.window->centralWidget()->isEnabled());
}

QTEST_MAIN(EmergencyStopShellTest)
#include "tstEmergencyStopShell.moc"
