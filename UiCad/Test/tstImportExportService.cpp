#include <QtTest>

#include "Services/FilesAdapter.h"

class TstImportExportService : public QObject
{
    Q_OBJECT
private slots:
    void importFilesForwardsToCallback();
    void importableExtensionsUsesExtensionsCallback();
    void importFileUsesImportOneCallback();
    void importImageAtUsesImportImageCallback();
    void dispatchImportCommandUsesDispatchCallback();
    void dispatchUnknownCommandReturnsFalse();
};

void TstImportExportService::importFilesForwardsToCallback()
{
    int calls = 0;
    QStringList received;
    CadUi::FilesAdapter files([&](const QStringList& files) {
        received = files;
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

void TstImportExportService::importableExtensionsUsesExtensionsCallback()
{
    QStringList recorded;
    CadUi::FilesAdapter files([&](const QStringList&) { return CadUi::ImportResult{}; });
    files.setExtensionsCallback([&](const QString& workbenchId) {
        recorded = { workbenchId };
        return recorded;
    });
    QCOMPARE(files.importableExtensions(QStringLiteral("2D")), QStringList{ "2D" });
}

void TstImportExportService::importFileUsesImportOneCallback()
{
    int calls = 0;
    QString receivedPath;
    CadUi::FileImportOptions receivedOptions;
    CadUi::FilesAdapter files([&](const QStringList&) { return CadUi::ImportResult{}; });
    files.setImportOneCallback([&](const QString& path, const CadUi::FileImportOptions& options) {
        receivedPath = path;
        receivedOptions = options;
        ++calls;
        CadUi::ImportResult result;
        result.ok = true;
        return result;
    });

    CadUi::FileImportOptions options;
    options.importAsNewDocument = true;
    options.autoFit = false;
    const CadUi::ImportResult result = files.importFile(QStringLiteral("a.dxf"), options);

    QCOMPARE(calls, 1);
    QCOMPARE(receivedPath, QStringLiteral("a.dxf"));
    QCOMPARE(receivedOptions.importAsNewDocument, true);
    QCOMPARE(receivedOptions.autoFit, false);
    QVERIFY(result.ok);
}

void TstImportExportService::importImageAtUsesImportImageCallback()
{
    int calls = 0;
    double worldX = 0.0;
    double worldY = 0.0;
    CadUi::FilesAdapter files([&](const QStringList&) { return CadUi::ImportResult{}; });
    files.setImportImageCallback([&](const QString& path, double wx, double wy) {
        Q_UNUSED(path);
        worldX = wx;
        worldY = wy;
        ++calls;
        CadUi::ImportResult result;
        result.ok = true;
        return result;
    });

    const CadUi::ImportResult result = files.importImageAt(QStringLiteral("img.png"), 1.5, 2.5);

    QCOMPARE(calls, 1);
    QCOMPARE(worldX, 1.5);
    QCOMPARE(worldY, 2.5);
    QVERIFY(result.ok);
}

void TstImportExportService::dispatchImportCommandUsesDispatchCallback()
{
    int calls = 0;
    bool handled = false;
    CadUi::FilesAdapter files([&](const QStringList&) { return CadUi::ImportResult{}; });
    files.setDispatchCallback([&](const QString& commandId, QWidget* parent) {
        Q_UNUSED(commandId);
        Q_UNUSED(parent);
        ++calls;
        handled = true;
        return true;
    });

    const bool ok = files.dispatchImportCommand(QStringLiteral("file.import_dxf"), nullptr);

    QCOMPARE(calls, 1);
    QVERIFY(ok);
    QVERIFY(handled);
}

void TstImportExportService::dispatchUnknownCommandReturnsFalse()
{
    int calls = 0;
    CadUi::FilesAdapter files([&](const QStringList&) { return CadUi::ImportResult{}; });
    files.setDispatchCallback([&](const QString&, QWidget*) {
        ++calls;
        return false;
    });

    const bool ok = files.dispatchImportCommand(QStringLiteral("no.such.cmd"), nullptr);

    QVERIFY(!ok);
    QCOMPARE(calls, 0);
}

QTEST_MAIN(TstImportExportService)
#include "tstImportExportService.moc"
