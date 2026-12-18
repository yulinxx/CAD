#include <QtTest>

#include <functional>
#include <memory>

#include "Composition/ApplicationCompositionRoot.h"
#include "Services/CadServices.h"
#include "Services/EditHistory.h"
#include "UI2D/Operation/OperationBus.h"
#include "UiCad/Edit.h"

namespace
{
class FakeEditSubscription final : public CadUi::IEditHistorySubscription
{
public:
    explicit FakeEditSubscription(std::function<void()> onDestroy)
        : m_onDestroy(std::move(onDestroy))
    {
    }

    ~FakeEditSubscription() override
    {
        if (m_onDestroy)
            m_onDestroy();
    }

private:
    std::function<void()> m_onDestroy;
};
}  // namespace

class TstEditHistory : public QObject
{
    Q_OBJECT
private slots:
    void forwardsStateAndCalls();
    void subscribeChangedUsesRaiiHandle();
    void operationCompletedFiltersFailures();
};

void TstEditHistory::forwardsStateAndCalls()
{
    bool canUndo = true;
    bool canRedo = false;
    int undos = 0;
    int redos = 0;

    CadUi::EditHistory history(
        [&] { return canUndo; }, [&] { return canRedo; }, [&] { ++undos; }, [&] { ++redos; },
        [](std::function<void()>) { return std::unique_ptr<CadUi::IEditHistorySubscription>{}; });

    QVERIFY(history.canUndo());
    QVERIFY(!history.canRedo());
    history.undo();
    history.redo();
    QCOMPARE(undos, 1);
    QCOMPARE(redos, 1);
}

void TstEditHistory::subscribeChangedUsesRaiiHandle()
{
    int subscribeCount = 0;
    int unsubscribeCount = 0;
    int notifications = 0;
    std::function<void()> backendHandler;

    CadUi::EditHistory history(
        [] { return false; }, [] { return false; }, [] {}, [] {},
        [&](std::function<void()> handler) {
            ++subscribeCount;
            if (!handler)
                return std::unique_ptr<CadUi::IEditHistorySubscription>{};
            backendHandler = std::move(handler);
            return std::unique_ptr<CadUi::IEditHistorySubscription>(
                new FakeEditSubscription([&] { ++unsubscribeCount; }));
        });

    QVERIFY(!history.subscribeChanged({}));
    QCOMPARE(subscribeCount, 0);

    auto subscription = history.subscribeChanged([&] { ++notifications; });
    QVERIFY(subscription);
    QCOMPARE(subscribeCount, 1);
    QVERIFY(static_cast<bool>(backendHandler));

    backendHandler();
    QCOMPARE(notifications, 1);

    subscription.reset();
    QCOMPARE(unsubscribeCount, 1);
}

void TstEditHistory::operationCompletedFiltersFailures()
{
    ApplicationCompositionRoot root;
    CadUi::CadServices services(root);
    OperationBus* bus = root.operationBus();
    QVERIFY(bus);

    int notifications = 0;
    auto subscription = services.history().subscribeChanged([&] { ++notifications; });
    QVERIFY(subscription);

    emit bus->operationCompleted(OperationId::Edit_Undo, false, QString{});
    QCOMPARE(notifications, 0);

    emit bus->operationCompleted(OperationId::Edit_Undo, true, QString{});
    QCOMPARE(notifications, 1);

    emit bus->undoStateChanged();
    QCOMPARE(notifications, 2);
}

QTEST_MAIN(TstEditHistory)
#include "tstEditHistory.moc"
