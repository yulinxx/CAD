#include <QtTest>

#include "Services/SelectionEvents.h"
#include "Composition/ApplicationCompositionRoot.h"

class TstSelectionEvents : public QObject
{
    Q_OBJECT
private slots:
    void sceneSelectionChangeNotifiesSubscribers();
    void unsubscribeStopsNotifications();
    void attachToNullSceneIsSafe();
};

void TstSelectionEvents::sceneSelectionChangeNotifiesSubscribers()
{
    ApplicationCompositionRoot root;
    CadUi::SelectionEvents events;
    events.attachToScene(root.sceneManager());

    int notified = 0;
    auto subscription = events.subscribeSelectionChanged([&] { ++notified; });

    Eg::SceneNotifier& notifier = const_cast<Eg::SceneNotifier&>(root.sceneManager()->notifier());
    notifier.notifySelectionChanged();

    QCOMPARE(notified, 1);
    subscription.reset();
    notifier.notifySelectionChanged();
    QCOMPARE(notified, 1);
}

void TstSelectionEvents::unsubscribeStopsNotifications()
{
    ApplicationCompositionRoot root;
    CadUi::SelectionEvents events;

    int notified = 0;
    auto subscription = events.subscribeSelectionChanged([&] { ++notified; });
    subscription.reset();
    QCOMPARE(notified, 0);
}

void TstSelectionEvents::attachToNullSceneIsSafe()
{
    CadUi::SelectionEvents events;
    events.attachToScene(nullptr); // 空安全
}

QTEST_MAIN(TstSelectionEvents)
#include "tstSelectionEvents.moc"
