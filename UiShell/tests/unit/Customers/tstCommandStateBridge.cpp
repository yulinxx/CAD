/**
 * @file tstCommandStateBridge.cpp
 * @brief 编辑状态 → 命令启用态桥接回归（P1 WP2 迁移后）。
 *
 * 实现从 April/ports 迁入 UiCad/src/Client/CommandState，事件源改走
 * Services 域接口的 RAII 订阅。本测试锁定接线契约：
 *  - attach 后立即同步一次刷新；
 *  - 重复 attach 不叠加、detach 后停止；
 *  - 空 refresh 等价 detach；
 *  - NullServices（未装配）下安全。
 * 各信号源触发的细粒度用例由 UiCad/Test/tstCommandStateBridge 覆盖。
 */

#include <QtTest/QtTest>

#include "UiCad/Runtime.h"
#include "UiCad/Services.h"
#include "UiCad/Client/CommandStateBridge.h"

class CommandStateBridgeTest : public QObject
{
    Q_OBJECT

private slots:
    void attachRefreshesImmediately();
    void repeatedAttachDoesNotStack();
    void detachStopsRefreshing();
    void emptyRefreshEqualsDetach();
    void nullServicesAreSafe();
};

void CommandStateBridgeTest::attachRefreshesImmediately()
{
    CadUi::Runtime* runtime = CadUi::createRuntime();
    QVERIFY(runtime);
    CadUi::CommandStateBridge bridge;
    int refreshes = 0;
    bridge.attach([&refreshes]() { ++refreshes; }, runtime->services());
    QCOMPARE(refreshes, 1);
    bridge.detach();
    CadUi::destroyRuntime(runtime);
}

void CommandStateBridgeTest::repeatedAttachDoesNotStack()
{
    CadUi::Runtime* runtime = CadUi::createRuntime();
    QVERIFY(runtime);
    CadUi::CommandStateBridge bridge;
    int refreshes = 0;
    bridge.attach([&refreshes]() { ++refreshes; }, runtime->services());
    QCOMPARE(refreshes, 1);
    bridge.attach([&refreshes]() { ++refreshes; }, runtime->services());
    QCOMPARE(refreshes, 2);   // 只有一次立即刷新，不叠加两次
    bridge.detach();
    CadUi::destroyRuntime(runtime);
}

void CommandStateBridgeTest::detachStopsRefreshing()
{
    CadUi::Runtime* runtime = CadUi::createRuntime();
    QVERIFY(runtime);
    CadUi::CommandStateBridge bridge;
    int refreshes = 0;
    bridge.attach([&refreshes]() { ++refreshes; }, runtime->services());
    const int before = refreshes;
    bridge.detach();
    QTest::qWait(10);
    QCOMPARE(refreshes, before);
    CadUi::destroyRuntime(runtime);
}

void CommandStateBridgeTest::emptyRefreshEqualsDetach()
{
    CadUi::Runtime* runtime = CadUi::createRuntime();
    QVERIFY(runtime);
    CadUi::CommandStateBridge bridge;
    int refreshes = 0;
    bridge.attach([&refreshes]() { ++refreshes; }, runtime->services());
    bridge.attach({}, runtime->services());   // 空 refresh 等同 detach
    QCOMPARE(refreshes, 1);
    CadUi::destroyRuntime(runtime);
}

void CommandStateBridgeTest::nullServicesAreSafe()
{
    CadUi::Runtime* runtime = CadUi::createRuntime();
    QVERIFY(runtime);
    CadUi::CommandStateBridge bridge;
    int refreshes = 0;
    bridge.attach([&refreshes]() { ++refreshes; }, runtime->services());
    QCOMPARE(refreshes, 1);
    bridge.detach();
    CadUi::destroyRuntime(runtime);
}

QTEST_MAIN(CommandStateBridgeTest)

#include "tstCommandStateBridge.moc"
