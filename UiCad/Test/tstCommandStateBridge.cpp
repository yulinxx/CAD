#include <QtTest>

#include "UiCad/Client/CommandStateBridge.h"
#include "Services/NullServices.h"

class TstCommandStateBridge : public QObject
{
    Q_OBJECT
private slots:
    void attachRefreshesImmediately();
    void reattachDoesNotStack();
    void detachStopsRefresh();
    void nullServicesAreSafe();
};

void TstCommandStateBridge::attachRefreshesImmediately()
{
    CadUi::NullServices services;
    CadUi::CommandStateBridge bridge;
    int refreshes = 0;

    bridge.attach([&] { ++refreshes; }, services);
    QCOMPARE(refreshes, 1);
}

void TstCommandStateBridge::reattachDoesNotStack()
{
    CadUi::NullServices services;
    CadUi::CommandStateBridge bridge;
    int refreshes = 0;
    const auto refresh = [&] { ++refreshes; };

    bridge.attach(refresh, services);
    bridge.attach(refresh, services);
    QCOMPARE(refreshes, 2);
}

void TstCommandStateBridge::detachStopsRefresh()
{
    CadUi::NullServices services;
    CadUi::CommandStateBridge bridge;
    int refreshes = 0;

    bridge.attach([&] { ++refreshes; }, services);
    bridge.detach();
    QCOMPARE(refreshes, 1);

    bridge.attach({}, services);
    QCOMPARE(refreshes, 1);
}

void TstCommandStateBridge::nullServicesAreSafe()
{
    CadUi::NullServices services;
    CadUi::CommandStateBridge bridge;
    bridge.attach([] {}, services);
    QVERIFY(true);
}

QTEST_MAIN(TstCommandStateBridge)
#include "tstCommandStateBridge.moc"
