#include <QtTest>

#include "Services/CommandExecutor.h"
#include "Composition/ApplicationCompositionRoot.h"

class TstCommandExecutor : public QObject
{
    Q_OBJECT
private slots:
    void knownCommandIdsAreKnown();
    void unknownCommandIsNotKnown();
    void has2DHandlerRequiresRegisteredHandler();
    void executeUnknownCommandReturnsUnmapped();
    void executeKnownCommandWithoutHandlerKeepsHandlerAbsent();
    void snapshot2DWithoutSelection();
};

void TstCommandExecutor::knownCommandIdsAreKnown()
{
    ApplicationCompositionRoot root;
    CadUi::CommandExecutor executor(root);
    QVERIFY(executor.isKnownCommand(QStringLiteral("file.import_all")));
    QVERIFY(executor.isKnownCommand(QStringLiteral("file.import_dxf")));
}

void TstCommandExecutor::unknownCommandIsNotKnown()
{
    ApplicationCompositionRoot root;
    CadUi::CommandExecutor executor(root);
    QVERIFY(!executor.isKnownCommand(QStringLiteral("no.such.command")));
}

void TstCommandExecutor::has2DHandlerRequiresRegisteredHandler()
{
    ApplicationCompositionRoot root;
    CadUi::CommandExecutor executor(root);
    QVERIFY(!executor.has2DHandler(QStringLiteral("file.import_all")));
}

void TstCommandExecutor::executeUnknownCommandReturnsUnmapped()
{
    ApplicationCompositionRoot root;
    CadUi::CommandExecutor executor(root);
    CadUi::CadCommandResult result = executor.execute2D(QStringLiteral("no.such.command"), QVariantMap{});
    QVERIFY(result.route == CadUi::CadCommandRoute::Unmapped);
    QVERIFY(!result.handlerPresent);
}

void TstCommandExecutor::executeKnownCommandWithoutHandlerKeepsHandlerAbsent()
{
    ApplicationCompositionRoot root;
    CadUi::CommandExecutor executor(root);
    CadUi::CadCommandResult result = executor.execute2D(QStringLiteral("file.import_all"), QVariantMap{});
    // 该命令在 catalog 中为 operation 路由（不经过 menu 路由），
    // 无 handler 时保持 handlerPresent == false。
    QVERIFY(!result.handlerPresent);
}

void TstCommandExecutor::snapshot2DWithoutSelection()
{
    ApplicationCompositionRoot root;
    CadUi::CommandExecutor executor(root);
    const CommandUiSnapshotBase snapshot = executor.snapshot2D();
    QVERIFY(!snapshot.hasSelection);
    QCOMPARE(snapshot.selectionCount, 0);
}

QTEST_MAIN(TstCommandExecutor)
#include "tstCommandExecutor.moc"
