#include <QtTest>

#include <QCoreApplication>
#include <QSignalSpy>

#include "UiCad/src/MultiDoc/DocumentLifecycle.h"

class TstDocumentLifecycle final : public QObject
{
    Q_OBJECT

private slots:
    void releasesOnlyAfterViewportAndTasksFinish()
    {
        CadUi::DocumentLifecycleHost host;
        QSignalSpy released(&host, &CadUi::DocumentLifecycleHost::releaseConfirmed);
        CadUi::DocumentLifecycle* item = host.registerDocument(QStringLiteral("doc-1"), 7);
        QVERIFY(item != nullptr);
        QCOMPARE(item->generation(), quint64(7));

        // 未关闭、仅拆除视口时不释放；重建后的新视口会重新标记 attached。
        host.setViewportAttached(QStringLiteral("doc-1"), true);
        host.markViewportDetached(QStringLiteral("doc-1"));
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 0);
        host.setViewportAttached(QStringLiteral("doc-1"), true);

        QVERIFY(host.beginAlgorithmTask(QStringLiteral("doc-1")));
        QVERIFY(host.beginAlgorithmTask(QStringLiteral("doc-1")));
        host.closeDocument(QStringLiteral("doc-1"));
        host.closeDocument(QStringLiteral("doc-1"));
        QVERIFY(!host.beginAlgorithmTask(QStringLiteral("doc-1")));
        QVERIFY(!host.beginSynchronousOperation(QStringLiteral("doc-1")));
        QVERIFY(host.isClosing(QStringLiteral("doc-1")));
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 0);

        // 视口已拆除但仍有任务时不能释放；每次计数结束只尝试一次排队。
        host.markViewportDetached(QStringLiteral("doc-1"));
        host.endAlgorithmTask(QStringLiteral("doc-1"));
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 0);
        host.endAlgorithmTask(QStringLiteral("doc-1"));
        host.endAlgorithmTask(QStringLiteral("doc-1"));  // 多余结束通知必须幂等。
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 1);
        QCOMPARE(released.at(0).at(0).toString(), QStringLiteral("doc-1"));
        QCOMPARE(released.at(0).at(1).toULongLong(), quint64(7));

        host.releaseLifecycle(QStringLiteral("doc-1"), 999);
        QVERIFY(host.contains(QStringLiteral("doc-1")));
        host.releaseLifecycle(QStringLiteral("doc-1"), 7);
        QVERIFY(!host.contains(QStringLiteral("doc-1")));
        host.releaseLifecycle(QStringLiteral("doc-1"), 7);
        QCOMPARE(released.count(), 1);
        QVERIFY(!host.beginAlgorithmTask(QStringLiteral("doc-1")));
    }

    void allowsCloseWithoutViewportAndTracksSyncOperations()
    {
        CadUi::DocumentLifecycleHost host;
        QSignalSpy released(&host, &CadUi::DocumentLifecycleHost::releaseConfirmed);
        host.registerDocument(QStringLiteral("doc-2"), 1);

        QVERIFY(host.beginSynchronousOperation(QStringLiteral("doc-2")));
        QVERIFY(host.beginSynchronousOperation(QStringLiteral("doc-2")));
        QVERIFY(!host.closeBlockReason(QStringLiteral("doc-2")).isEmpty());
        host.endSynchronousOperation(QStringLiteral("doc-2"));
        QVERIFY(!host.closeBlockReason(QStringLiteral("doc-2")).isEmpty());
        host.endSynchronousOperation(QStringLiteral("doc-2"));
        QVERIFY(host.closeBlockReason(QStringLiteral("doc-2")).isEmpty());
        host.endSynchronousOperation(QStringLiteral("doc-2"));

        host.closeDocument(QStringLiteral("doc-2"));
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 1);
        QCOMPARE(host.closeBlockReason(QStringLiteral("missing")), QString());

        // 已移除条目收到迟到任务结束通知时不得重新创建。
        host.endAlgorithmTask(QStringLiteral("missing"));
        QVERIFY(!host.contains(QStringLiteral("missing")));
    }

    void queuedReleaseRejectsStaleGeneration()
    {
        CadUi::DocumentLifecycleHost host;
        QSignalSpy released(&host, &CadUi::DocumentLifecycleHost::releaseConfirmed);
        host.registerDocument(QStringLiteral("doc-generation"), 3);
        host.closeDocument(QStringLiteral("doc-generation"));

        // 排队释放尚未执行时，旧代次必须失效；同名新文档不能被旧任务误删。
        host.releaseLifecycle(QStringLiteral("doc-generation"), 3);
        host.registerDocument(QStringLiteral("doc-generation"), 4);
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 0);
        QVERIFY(host.contains(QStringLiteral("doc-generation")));

        host.closeDocument(QStringLiteral("doc-generation"));
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 1);
        QCOMPARE(released.at(0).at(1).toULongLong(), quint64(4));
    }
};

QTEST_GUILESS_MAIN(TstDocumentLifecycle)
#include "tstDocumentLifecycle.moc"
