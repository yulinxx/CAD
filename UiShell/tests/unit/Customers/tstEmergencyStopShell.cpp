/**
 * @file tstEmergencyStopShell.cpp
 * @brief 急停浮层在 UiShell 宿主窗口上的承载回归（S6/S3 迁移后）。
 *
 * 迁移后浮层只依赖 CadUi::ISafetyService，开始加工只经 ICommandExecutor；
 * 测试覆盖：
 *  - 浮层挂载到 IShellRuntime::overlayHost()；
 *  - 2D/3D 切换与中央视图重建不丢浮层，急停只读态持续生效；
 *  - 宿主窗口 resize 后浮层跟随，且保持置顶、独立于被禁用的中央区；
 *  - 重启 latch 进入只读后，仍可从浮层确认复位并开始加工。
 */

#include <QtTest/QtTest>

#include <QApplication>
#include <QDockWidget>
#include <QMainWindow>
#include <QMenuBar>
#include <QPushButton>
#include <QToolBar>
#include <QWidget>

#include <functional>
#include <map>
#include <memory>
#include <utility>
#include <vector>

#include "TestHelpers.h"
#include "UiShell/Assembly/IShellRuntime.h"
#include "UiShell/Assembly/ShellServices.h"

#include "UiCad/Client/EmergencyStopOverlay.h"
#include "UiCad/Client/EmergencyStopShellBinding.h"
#include "Services/NullServices.h"
#include "UiCad/Safety.h"
#include "UiCad/Services.h"

namespace
{
class FakeSafetySubscription final : public CadUi::ISafetySubscription
{
public:
    explicit FakeSafetySubscription(std::function<void()> onDestroy)
        : m_onDestroy(std::move(onDestroy))
    {
    }

    ~FakeSafetySubscription() override
    {
        if (m_onDestroy)
            m_onDestroy();
    }

private:
    std::function<void()> m_onDestroy;
};

class FakeSafety final : public CadUi::ISafetyService
{
public:
    explicit FakeSafety(CadUi::SafetyState initial = CadUi::SafetyState::Normal,
        bool physicalResetObserved = false)
        : m_state(initial)
        , m_physicalReset(physicalResetObserved)
    {
    }

    bool isAvailable() const override { return true; }

    bool isReadOnly() const override { return m_state == CadUi::SafetyState::EmergencyStopped; }

    void setReadOnly(bool readOnly) override
    {
        if (readOnly)
            triggerEmergencyStop();
    }

    void triggerEmergencyStop() override
    {
        m_state = CadUi::SafetyState::EmergencyStopped;
        ++emergencyRequests;
        notify();
    }

    CadUi::SafetyState state() const override { return m_state; }

    bool canConfirmReset() const override
    {
        return m_state == CadUi::SafetyState::EmergencyStopped && m_physicalReset;
    }

    bool confirmReset() override
    {
        if (!canConfirmReset())
            return false;
        m_state = CadUi::SafetyState::ResetConfirmed;
        notify();
        return true;
    }

    bool isPhysicalResetObserved() const override { return m_physicalReset; }

    bool isMonitoringAvailable() const override { return true; }

    std::unique_ptr<CadUi::ISafetySubscription> subscribeChanged(std::function<void()> handler) override
    {
        if (!handler)
            return nullptr;
        const quint64 id = m_nextId++;
        m_handlers.emplace(id, std::move(handler));
        return std::unique_ptr<CadUi::ISafetySubscription>(
            new FakeSafetySubscription([this, id]() { m_handlers.erase(id); }));
    }

    void setPhysicalReset(bool observed)
    {
        if (m_physicalReset == observed)
            return;
        m_physicalReset = observed;
        notify();
    }

    int emergencyRequests = 0;

private:
    void notify()
    {
        std::vector<std::function<void()>> handlers;
        handlers.reserve(m_handlers.size());
        for (const auto& entry : m_handlers)
            handlers.push_back(entry.second);
        for (const auto& handler : handlers)
            handler();
    }

    CadUi::SafetyState m_state = CadUi::SafetyState::Normal;
    bool m_physicalReset = false;
    quint64 m_nextId = 1;
    std::map<quint64, std::function<void()>> m_handlers;
};

class FakeExecutor final : public CadUi::ICommandExecutor
{
public:
    CadUi::CadCommandResult execute2D(const QString& commandId, const QVariantMap&) override
    {
        m_startedCommands.append(commandId);
        return {};
    }

    bool has2DHandler(const QString&) const override { return false; }
    bool isKnownCommand(const QString&) const override { return false; }
    CommandUiSnapshotBase snapshot2D() const override { return {}; }

#if BUILD_UI3D
    CadUi::CadCommandResult execute3D(const QString&, const QVariantMap&) override { return {}; }
    bool has3DHandler(const QString&) const override { return false; }
    CommandUiSnapshot3D snapshot3D() const override { return {}; }
#endif

    void setActiveToolHandler(CadUi::ICommandExecutor::ActiveToolHandler) override {}

    const QStringList& startedCommands() const { return m_startedCommands; }

private:
    QStringList m_startedCommands;
};

class TestServices final : public CadUi::Services
{
public:
    TestServices(CadUi::ISafetyService& safety, CadUi::ICommandExecutor& executor)
        : m_safety(safety)
        , m_executor(executor)
    {
    }

    CadUi::IDocumentService& documents() override { return m_null.documents(); }
    ISelectionService& selection() override { return m_null.selection(); }
    CadUi::IPropertyTarget& properties() override { return m_null.properties(); }
    CadUi::IEditHistory& history() override { return m_null.history(); }
    CadUi::IImportExport& files() override { return m_null.files(); }
    CadUi::IViewService& view() override { return m_null.view(); }
    CadUi::ISafetyService& safety() override { return m_safety; }
    CadUi::ILaserJobService& laserJobs() override { return m_null.laserJobs(); }
    CadUi::IKitFactory& kit() override { return m_null.kit(); }
    AA::ICommandCatalog& commandCatalog() override { return m_null.commandCatalog(); }
    AA::ICommandInvoker& commandInvoker() override { return m_null.commandInvoker(); }
    AA::ICommandState& commandState() override { return m_null.commandState(); }
    CadUi::ICommandExecutor& commandExecutor() override { return m_executor; }
    CadUi::ILayerService& layers() override { return m_null.layers(); }
    CadUi::ISelectionEvents& selectionEvents() override { return m_null.selectionEvents(); }
    CadUi::IAlgorithmHost& algorithms() override { return m_null.algorithms(); }
    CadUi::IMultiDocumentHost& multiDocument() override { return m_null.multiDocument(); }
    CadUi::ISceneBinding& sceneBinding() override { return m_null.sceneBinding(); }
    CadUi::ISceneTree2D& sceneTree2D() override { return m_null.sceneTree2D(); }
    CadUi::ISceneTreeEvents2D& sceneTreeEvents2D() override { return m_null.sceneTreeEvents2D(); }
    CadUi::ISceneTree3D& sceneTree3D() override { return m_null.sceneTree3D(); }
    CadUi::ISceneTreeEvents3D& sceneTreeEvents3D() override { return m_null.sceneTreeEvents3D(); }

private:
    CadUi::NullServices m_null;
    CadUi::ISafetyService& m_safety;
    CadUi::ICommandExecutor& m_executor;
};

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

    FakeSafety safety;
    FakeExecutor executor;
    TestServices services(safety, executor);
    CadUi::EmergencyStopShellBinding binding;
    binding.attach(fixture.runtime.get(), services);

    CadUi::EmergencyStopOverlay* overlay = binding.overlay();
    QVERIFY(overlay);
    QVERIFY(!overlay->isVisible());
    QVERIFY(fixture.window->centralWidget()->isEnabled());

    overlay->emergencyButton()->click();
    QCOMPARE(safety.emergencyRequests, 1);
    QVERIFY(safety.isReadOnly());
    QTRY_VERIFY(overlay->isVisible());
    QVERIFY(!fixture.window->centralWidget()->isEnabled());
    QVERIFY(!fixture.window->findChild<QToolBar*>(QStringLiteral("emergencyTestToolBar"))->isEnabled());
    QVERIFY(!fixture.window->findChild<QDockWidget*>(QStringLiteral("emergencyTestDock"))->isEnabled());

    // 切换工作台并重建中央视图：浮层与只读态都不能丢。
    for (const QString& workbench : { QStringLiteral("3D"), QStringLiteral("2D") })
    {
        fixture.runtime->setActiveWorkbenchId(workbench);
        fixture.runtime->refreshCenterView();
        QCoreApplication::processEvents();

        QVERIFY2(overlay->isVisible(), qPrintable(QStringLiteral("overlay lost after switching to %1").arg(workbench)));
        QVERIFY(!fixture.window->centralWidget()->isEnabled());
        QVERIFY(overlay->isEnabled());
    }

    safety.setPhysicalReset(true);
    QVERIFY(overlay->confirmResetButton()->isEnabled());
    overlay->confirmResetButton()->click();
    QVERIFY(safety.state() == CadUi::SafetyState::ResetConfirmed);
    QVERIFY(!safety.isReadOnly());
    QVERIFY(fixture.window->centralWidget()->isEnabled());
    // ResetConfirmed 仍属急停流程：浮层保留 Start Processing，不能提前消失。
    QVERIFY(overlay->isVisible());
    QVERIFY(overlay->startLaserButton()->isEnabled());
    overlay->startLaserButton()->click();
    QCOMPARE(executor.startedCommands().size(), qsizetype(1));
    QCOMPARE(executor.startedCommands().first(), QStringLiteral("laser.start_process"));
}

void EmergencyStopShellTest::overlayFollowsResizeAndStaysOnTop()
{
    ShellFixture fixture;
    QVERIFY(fixture.runtime);
    QVERIFY(fixture.runtime->overlayHost());

    FakeSafety safety;
    FakeExecutor executor;
    TestServices services(safety, executor);
    CadUi::EmergencyStopShellBinding binding;
    binding.attach(fixture.runtime.get(), services);
    CadUi::EmergencyStopOverlay* overlay = binding.overlay();
    QVERIFY(overlay);

    safety.triggerEmergencyStop();
    QTRY_VERIFY(overlay->isVisible());

    // 独立置顶窗口：不挂在被只读禁用的中央区下面。
    QVERIFY(overlay->isWindow());
    QVERIFY(overlay->windowFlags().testFlag(Qt::WindowStaysOnTopHint));
    QCOMPARE(overlay->parentWidget(), nullptr);

    const int xBefore = overlay->x();
    fixture.window->resize(1200, 800);
    fixture.window->move(fixture.window->x() + 40, fixture.window->y() + 20);
    QCoreApplication::processEvents();

    QTRY_VERIFY(overlay->x() > xBefore);
    QVERIFY(overlay->geometry().right() <= fixture.window->frameGeometry().right());
    QVERIFY(overlay->isVisible());
}

void EmergencyStopShellTest::latchedRestartIsResettableFromShellOverlay()
{
    ShellFixture fixture;
    QVERIFY(fixture.runtime);
    QVERIFY(fixture.runtime->overlayHost());

    FakeSafety safety(CadUi::SafetyState::EmergencyStopped, true);
    FakeExecutor executor;
    TestServices services(safety, executor);
    CadUi::EmergencyStopShellBinding binding;
    binding.attach(fixture.runtime.get(), services);
    CadUi::EmergencyStopOverlay* overlay = binding.overlay();
    QVERIFY(overlay);

    QTRY_VERIFY(overlay->isVisible());
    QVERIFY(overlay->confirmResetButton()->isEnabled());
    overlay->confirmResetButton()->click();

    QVERIFY(safety.state() == CadUi::SafetyState::ResetConfirmed);
    QVERIFY(executor.startedCommands().isEmpty());
    QVERIFY(fixture.window->centralWidget()->isEnabled());
    QVERIFY(overlay->isVisible());
    QVERIFY(overlay->startLaserButton()->isEnabled());
}

void EmergencyStopShellTest::overlayAttachesWhenWindowComesOnline()
{
    AA::test::FakeCenterViewProvider center;
    AA::ShellServices services;
    services.centerView = &center;
    AA::ApiPtr<AA::IShellRuntime> runtime =
        AA::test::buildRuntime(AA::test::minimalProfileJson(QStringLiteral("estop")), services);
    QVERIFY(runtime);

    FakeSafety safety;
    FakeExecutor executor;
    TestServices testServices(safety, executor);
    CadUi::EmergencyStopShellBinding binding;
    binding.attach(runtime.get(), testServices);
    QVERIFY(binding.overlay() != nullptr);
    // 生产顺序：bindRuntime() 先于 attachWindow()，此时还没有宿主窗口。
    QVERIFY(runtime->overlayHost() == nullptr);

    safety.triggerEmergencyStop();
    QVERIFY(safety.isReadOnly());

    auto window = std::make_unique<QMainWindow>();
    window->resize(640, 480);
    window->show();
    QVERIFY(runtime->attachWindow(window.get()));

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
