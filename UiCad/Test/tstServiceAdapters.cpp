#include <QtTest>

#include "Services/FilesAdapter.h"
#include "Services/SafetyAdapter.h"
#include "Services/ViewAdapter.h"
#include "UiCad/Kit/Properties.h"
#include "UiCad/Kit/SceneTree.h"
#include "UiCad/Kit/Widgets.h"

class TstServiceAdapters : public QObject
{
    Q_OBJECT
private slots:
    void safetyForwardsReadOnly();
    void filesForwardsFileList();
    void viewRefreshesOnce();
    void kitHeadersForward();
};

void TstServiceAdapters::safetyForwardsReadOnly()
{
    bool readOnly = false;
    int writes = 0;
    CadUi::SafetyAdapter safety(
        [&] { return readOnly; },
        [&](bool value) {
            readOnly = value;
            ++writes;
        });
    QVERIFY(!safety.isReadOnly());
    safety.setReadOnly(true);
    QVERIFY(safety.isReadOnly());
    QCOMPARE(writes, 1);
    QVERIFY(readOnly);
}

void TstServiceAdapters::filesForwardsFileList()
{
    QStringList received;
    int calls = 0;
    CadUi::FilesAdapter files([&](const QStringList& list) {
        received = list;
        ++calls;
        CadUi::ImportResult result;
        result.ok = true;
        result.documentsCreated = 1;
        return result;
    });

    const CadUi::ImportResult result = files.importFiles({ "a.apr" });

    QCOMPARE(calls, 1);
    QCOMPARE(received, QStringList{ "a.apr" });
    QVERIFY(result.ok);
    QCOMPARE(result.documentsCreated, 1);
}

void TstServiceAdapters::viewRefreshesOnce()
{
    int refreshes = 0;
    int refreshedDocument = -1;
    CadUi::ViewAdapter view(
        [&](int documentId) {
            ++refreshes;
            refreshedDocument = documentId;
        },
        [](const CadUi::ViewRequest&) {});

    view.refresh(7);

    QCOMPARE(refreshes, 1);
    QCOMPARE(refreshedDocument, 7);
}

void TstServiceAdapters::kitHeadersForward()
{
    PropertyModel properties;
    QVERIFY(!properties.hasSelection);

    SceneTreeTopology2D tree2D;
    QCOMPARE(tree2D.topLevel.size(), 0);

    SceneTreeModel3D tree3D;
    QCOMPARE(tree3D.nodes.size(), 0);
}

QTEST_MAIN(TstServiceAdapters)
#include "tstServiceAdapters.moc"
