#include <QtTest>
#include "Services/EditHistory.h"

class TstEditHistory : public QObject
{
    Q_OBJECT
private slots:
    void forwardsStateAndCalls();
};

void TstEditHistory::forwardsStateAndCalls()
{
    bool canUndo = true, canRedo = false;
    int undos = 0, redos = 0;
    QObject notifier;
    CadUi::EditHistory history(
        [&] { return canUndo; }, [&] { return canRedo; },
        [&] { ++undos; }, [&] { ++redos; }, &notifier);
    QVERIFY(history.canUndo());
    QVERIFY(!history.canRedo());
    history.undo();
    history.redo();
    QCOMPARE(undos, 1);
    QCOMPARE(redos, 1);
    QCOMPARE(history.changeNotifier(), &notifier);
}
QTEST_MAIN(TstEditHistory)
#include "tstEditHistory.moc"
