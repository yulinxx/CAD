#include <QtTest>

#include <memory>

#include <QMainWindow>
#include <QSettings>

#include "Services/ProductInfoStore.h"
#include "UiCad/Ports/LaserProcess.h"
#include "UiCad/ProductInfo.h"
#include "UiCad/Runtime.h"
#include "UiCad/Services.h"

namespace
{
using RuntimePtr = std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)>;

RuntimePtr makeRuntime()
{
    return RuntimePtr(CadUi::createRuntime(), &CadUi::destroyRuntime);
}

CadUi::ProductInfo testProductInfo(const QString& application = QStringLiteral("UiCadTest"),
                                   const QString& organization = QStringLiteral("UiCadTest"))
{
    CadUi::ProductInfo info;
    info.applicationName = application;
    info.organizationName = organization;
    info.fileFilterName = QStringLiteral("UiCad Test File");
    info.screenshotsSubdir = QStringLiteral("UiCadTest/Screenshots");
    return info;
}
} // namespace

class TstRuntime : public QObject
{
    Q_OBJECT
private slots:
    void buildWithoutHostWindowFails();
    void servicesAndShutdownAreSafeBeforeBuild();
    void buildWithRealHostWindowSucceeds();
    void buildRejectsForeignCompositionRoot();
    void productInfoIsInjectedBeforeEmergencyStopReadsIt();
    void activeSceneAccessFallsBackToNullBeforeBuild();
    void activeSceneAccessIsRealAfterBuild();
};

// 没有宿主窗口时 build() 必须失败且不崩溃：组合根要求主窗口才能装配。
void TstRuntime::buildWithoutHostWindowFails()
{
    RuntimePtr runtime = makeRuntime();
    QVERIFY(runtime);

    QVERIFY(!runtime->build(nullptr, CadUi::ProductInfo{}));
}

// build() 之前 services() 仍返回可用的空服务；shutdown() 可重复调用。
void TstRuntime::servicesAndShutdownAreSafeBeforeBuild()
{
    RuntimePtr runtime = makeRuntime();
    QVERIFY(runtime);

    QCOMPARE(runtime->services().history().canUndo(), false);
    QCOMPARE(runtime->services().laserJobs().isAvailable(), false);

    runtime->setShellHost(nullptr);
    runtime->shutdown();
    runtime->shutdown();
}

// 真实 QMainWindow（offscreen）装配成功后，服务聚合必须切换到组合根实现。
void TstRuntime::buildWithRealHostWindowSucceeds()
{
    QMainWindow window;
    RuntimePtr runtime = makeRuntime();
    QVERIFY(runtime);

    QVERIFY(runtime->build(&window, testProductInfo()));
    CadUi::Services& services = runtime->services();
    QVERIFY(services.kit().isAvailable());
    QVERIFY(services.laserJobs().isAvailable());
    QCOMPARE(services.laserJobs().isRunning(), false);

    runtime->shutdown();
    // shutdown 后回到始终有效的空服务，不留下悬空引用。
    QCOMPARE(runtime->services().kit().isAvailable(), false);
}

// build 前 activeSceneAccess 回退到空实现：无活动场景时失败并给出明确原因。
void TstRuntime::activeSceneAccessFallsBackToNullBeforeBuild()
{
    RuntimePtr runtime = makeRuntime();
    QVERIFY(runtime);

    QString error;
    QCOMPARE(runtime->services().activeSceneAccess().importFileGuarded("A", "x.dxf", &error), false);
    QVERIFY(error.contains(QStringLiteral("not available")));

    bool called = false;
    error.clear();
    QCOMPARE(runtime->services().activeSceneAccess().withActiveScene2D(
                 [&](const CadUi::ActiveSceneHandle&) { called = true; return true; }, &error),
             false);
    QCOMPARE(called, false);
}

// build 后 activeSceneAccess 切到真实实现：错误原因来自"文档不可用"而非"访问口未接线"。
void TstRuntime::activeSceneAccessIsRealAfterBuild()
{
    QMainWindow window;
    RuntimePtr runtime = makeRuntime();
    QVERIFY(runtime);
    QVERIFY(runtime->build(&window, testProductInfo()));

    QString error;
    QCOMPARE(runtime->services().activeSceneAccess().importFileGuarded("missing", "x.dxf", &error), false);
    QVERIFY(error.contains(QStringLiteral("Document is not available")));

    bool called = false;
    error.clear();
    QCOMPARE(runtime->services().activeSceneAccess().withActiveScene2D(
                 [&](const CadUi::ActiveSceneHandle&) { called = true; return true; }, &error),
             false);
    QCOMPARE(called, false);
    QVERIFY(error.contains(QStringLiteral("No active 2D scene")));

    runtime->shutdown();
}

// 进程内只允许一个活动 Runtime：已有实例时必须拒绝，释放后才可再装配。
void TstRuntime::buildRejectsForeignCompositionRoot()
{
    QMainWindow firstWindow;
    QMainWindow secondWindow;
    RuntimePtr first = makeRuntime();
    RuntimePtr second = makeRuntime();
    QVERIFY(first && second);

    QVERIFY(first->build(&firstWindow, testProductInfo()));
    QVERIFY(!second->build(&secondWindow, testProductInfo()));

    first->shutdown();
    QVERIFY(second->build(&secondWindow, testProductInfo()));
    second->shutdown();
}

// 组合根构造 EmergencyStopController 时会读取产品标识决定 QSettings 身份。
// 先按注入身份写入闭锁，再 build()：若标识注入晚于读取，控制器就读不到该闭锁。
void TstRuntime::productInfoIsInjectedBeforeEmergencyStopReadsIt()
{
    const QString organization = QStringLiteral("UiCadTstOrg");
    const QString application = QStringLiteral("UiCadTstApp");
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, organization, application);
    settings.clear();
    settings.setValue(QStringLiteral("safety/emergencyStopLatched"), true);
    settings.sync();

    const CadUi::ProductInfo previous = CadUi::productInfo();
    {
        QMainWindow window;
        RuntimePtr runtime = makeRuntime();
        QVERIFY(runtime);
        QVERIFY(runtime->build(&window, testProductInfo(application, organization)));
        QVERIFY2(runtime->services().safety().isReadOnly(),
            "EmergencyStopController must read ProductInfo injected before composition-root construction");
        runtime->shutdown();
    }
    CadUi::setProductInfo(previous);

    settings.clear();
    settings.sync();
}

QTEST_MAIN(TstRuntime)
#include "tstRuntime.moc"
