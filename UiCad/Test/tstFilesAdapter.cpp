#include <QtTest>

#include <QStringList>

#include "Services/FilesAdapter.h"
#include "UiCad/Files.h"

class TstFilesAdapter : public QObject
{
    Q_OBJECT
private slots:
    void delegatesImportImageAndExtensions();
    void progressImportFallsBackToImportFile();
    void dispatchImportCommandOnlyForImportCommands();
};

void TstFilesAdapter::delegatesImportImageAndExtensions()
{
    int importFilesCalls = 0;
    CadUi::FilesAdapter adapter(
        [&](const QStringList&) {
            ++importFilesCalls;
            CadUi::ImportResult result;
            result.ok = true;
            return result;
        });

    adapter.setExtensionsCallback([](const QString& workbench) { return QStringList{workbench + QStringLiteral(".dxf")}; });
    adapter.setImportImageCallback([](const QString& path, double x, double y) {
        CadUi::ImportResult result;
        result.ok = path == QStringLiteral("image.png") && x == 12.5 && y == -3.0;
        return result;
    });
    adapter.setIsImageExtensionCallback([](const QString& ext) {
        return ext == QStringLiteral("png") || ext == QStringLiteral("jpg");
    });

    QCOMPARE(adapter.importableExtensions(QStringLiteral("2D")), QStringList{QStringLiteral("2D.dxf")});
    QVERIFY(adapter.isImageExtension(QStringLiteral("png")));
    QVERIFY(adapter.isImageExtension(QStringLiteral("jpg")));
    QVERIFY(!adapter.isImageExtension(QStringLiteral("dxf")));

    const CadUi::ImportResult image = adapter.importImageAt(QStringLiteral("image.png"), 12.5, -3.0);
    QVERIFY(image.ok);
    QCOMPARE(importFilesCalls, 0);

    QVERIFY(adapter.importFiles(QStringList{QStringLiteral("a.dxf")}).ok);
    QCOMPARE(importFilesCalls, 1);
}

void TstFilesAdapter::progressImportFallsBackToImportFile()
{
    int importOneCalls = 0;
    int progressCalls = 0;
    CadUi::FilesAdapter adapter([](const QStringList&) { return CadUi::ImportResult{}; });
    adapter.setImportOneCallback([&](const QString&, const CadUi::FileImportOptions&) {
        ++importOneCalls;
        CadUi::ImportResult result;
        result.ok = true;
        return result;
    });

    QVERIFY(adapter.importFileWithProgress(QStringLiteral("a.dxf"), {}, nullptr).ok);
    QCOMPARE(importOneCalls, 1);
    QCOMPARE(progressCalls, 0);

    adapter.setImportWithProgressCallback([&](const QString&, const CadUi::FileImportOptions&, QWidget*) {
        ++progressCalls;
        CadUi::ImportResult result;
        result.ok = true;
        return result;
    });
    QVERIFY(adapter.importFileWithProgress(QStringLiteral("a.dxf"), {}, nullptr).ok);
    QCOMPARE(progressCalls, 1);
}

void TstFilesAdapter::dispatchImportCommandOnlyForImportCommands()
{
    int dispatchCalls = 0;
    CadUi::FilesAdapter adapter([](const QStringList&) { return CadUi::ImportResult{}; });
    adapter.setDispatchCallback([&](const QString& commandId, QWidget*) {
        ++dispatchCalls;
        return commandId == QStringLiteral("file.import_dxf");
    });

    QVERIFY(adapter.dispatchImportCommand(QStringLiteral("file.import_dxf"), nullptr));
    QCOMPARE(dispatchCalls, 1);
    QVERIFY(!adapter.dispatchImportCommand(QStringLiteral("edit.undo"), nullptr));
    QCOMPARE(dispatchCalls, 1);
}

QTEST_MAIN(TstFilesAdapter)
#include "tstFilesAdapter.moc"
