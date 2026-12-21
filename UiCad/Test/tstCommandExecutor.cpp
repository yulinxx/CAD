#include <QtTest>

#include "Services/CommandExecutor.h"
#include "Composition/ApplicationCompositionRoot.h"

#if defined(BUILD_UI3D) && BUILD_UI3D
#include "DefaultViewportFactory.h"
#include "Engine3D/SceneManager3D.h"
#include "UI3D/Operation/CommandActionHub3D.h"
#include "UI3D/Operation/OperationBus3D.h"
#endif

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
    void snapshot2DReportsUndoRedoAvailability();
#if defined(BUILD_UI3D) && BUILD_UI3D
    void snapshot3DReflectsDisplayState();
    void toolpathXrayOperationTogglesDisplayState();
#endif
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

void TstCommandExecutor::snapshot2DReportsUndoRedoAvailability()
{
    ApplicationCompositionRoot root;
    CadUi::CommandExecutor executor(root);
    IUndoRedoManager* undoRedo = root.undoRedoManager();
    QVERIFY(undoRedo);

    CommandUiSnapshotBase snapshot = executor.snapshot2D();
    QVERIFY(!snapshot.canUndo);
    QVERIFY(!snapshot.canRedo);

    undoRedo->executeCommand(
        new UndoRedoManager::LambdaCommand([] {}, [] {}, "snapshot-test"));
    snapshot = executor.snapshot2D();
    QVERIFY(snapshot.canUndo);
    QVERIFY(!snapshot.canRedo);

    undoRedo->undo();
    snapshot = executor.snapshot2D();
    QVERIFY(!snapshot.canUndo);
    QVERIFY(snapshot.canRedo);
}

#if defined(BUILD_UI3D) && BUILD_UI3D
void TstCommandExecutor::snapshot3DReflectsDisplayState()
{
    ApplicationCompositionRoot root;
    Eg::SceneManager3D scene;
    CadPorts::DefaultViewportFactory factory;
    factory.setSceneManager3D(&scene);

    CadUi::CommandExecutor executor(root);
    executor.setViewportFactory(&factory);

    CadPorts::ViewDisplayState3D& display = factory.services3D().displayState3D();
    display.wireframe = true;
    display.showGrid = false;
    display.showBBox = false;
    display.showFloor = false;
    display.toolpathXray = true;

    const CommandUiSnapshot3D snapshot = executor.snapshot3D();
    QVERIFY(snapshot.wireframe);
    QVERIFY(!snapshot.grid);
    QVERIFY(!snapshot.bbox);
    QVERIFY(!snapshot.floor);
    QVERIFY(snapshot.toolpathXray);
}

void TstCommandExecutor::toolpathXrayOperationTogglesDisplayState()
{
    Eg::SceneManager3D scene;
    CadPorts::DefaultViewportFactory factory;
    factory.setSceneManager3D(&scene);

    CadPorts::ViewDisplayState3D& display = factory.services3D().displayState3D();
    OperationBus3D* bus = factory.services3D().operationBus();
    QVERIFY(bus);
    QVERIFY(bus->hasOperation(OperationId3D::View_ToolpathXray));
    QVERIFY(!display.toolpathXray);

    OperationRequest3D request;
    request.id = OperationId3D::View_ToolpathXray;
    const OperationResult3D on = bus->run(request);
    QVERIFY(on.success);
    QVERIFY(display.toolpathXray);

    request.params.insert(QStringLiteral("checked"), false);
    const OperationResult3D off = bus->run(request);
    QVERIFY(off.success);
    QVERIFY(!display.toolpathXray);
}
#endif

QTEST_MAIN(TstCommandExecutor)
#include "tstCommandExecutor.moc"
