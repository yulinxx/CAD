#include <QtTest>

#include <functional>
#include <memory>

#include "Services/SafetyAdapter.h"
#include "UiCad/Safety.h"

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
}  // namespace

class TstSafetyAdapter : public QObject
{
    Q_OBJECT
private slots:
    void forwardsQueriesAndTrigger();
    void subscribeChangedUsesRaiiHandle();
};

void TstSafetyAdapter::forwardsQueriesAndTrigger()
{
    bool readOnly = false;
    int setCalls = 0;
    int triggerCalls = 0;

    CadUi::SafetyAdapter adapter(
        [&] { return readOnly; },
        [&](bool value) {
            ++setCalls;
            readOnly = value;
        });
    adapter.setAvailableCallback([] { return true; });
    adapter.setStateQuery([] { return CadUi::SafetyState::ResetConfirmed; });
    adapter.setCanConfirmResetCallback([] { return true; });
    adapter.setConfirmResetCallback([] { return true; });
    adapter.setPhysicalResetObservedQuery([] { return true; });
    adapter.setMonitoringAvailableQuery([] { return true; });
    adapter.setTriggerCallback([&] { ++triggerCalls; });

    QVERIFY(adapter.isAvailable());
    QVERIFY(adapter.state() == CadUi::SafetyState::ResetConfirmed);
    QVERIFY(adapter.canConfirmReset());
    QVERIFY(adapter.confirmReset());
    QVERIFY(adapter.isPhysicalResetObserved());
    QVERIFY(adapter.isMonitoringAvailable());

    adapter.setReadOnly(true);
    QVERIFY(readOnly);
    QCOMPARE(setCalls, 1);

    adapter.triggerEmergencyStop();
    QCOMPARE(triggerCalls, 1);
}

void TstSafetyAdapter::subscribeChangedUsesRaiiHandle()
{
    int subscribeCalls = 0;
    int unsubscribeCalls = 0;
    int notifications = 0;
    std::function<void()> backendHandler;

    CadUi::SafetyAdapter adapter([] { return false; }, [](bool) {});
    adapter.setSubscribeCallback(
        [&](std::function<void()> handler) {
            ++subscribeCalls;
            if (!handler)
                return std::unique_ptr<CadUi::ISafetySubscription>{};
            backendHandler = std::move(handler);
            return std::unique_ptr<CadUi::ISafetySubscription>(
                new FakeSafetySubscription([&] { ++unsubscribeCalls; }));
        });

    QVERIFY(!adapter.subscribeChanged({}));
    QCOMPARE(subscribeCalls, 0);

    auto subscription = adapter.subscribeChanged([&] { ++notifications; });
    QVERIFY(subscription);
    QVERIFY(static_cast<bool>(backendHandler));
    backendHandler();
    QCOMPARE(notifications, 1);

    subscription.reset();
    QCOMPARE(unsubscribeCalls, 1);
}

QTEST_MAIN(TstSafetyAdapter)
#include "tstSafetyAdapter.moc"
