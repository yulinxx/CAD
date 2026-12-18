#include <QtTest/QtTest>

#include <QStringList>

#include "OperationCommandSink.h"
#include "Services/NullServices.h"
#include "UiCad/Commands.h"
#include "UiCad/Files.h"
#include "UiCad/Services.h"

namespace
{
class FakeExecutor final : public CadUi::ICommandExecutor
{
public:
    CadUi::CadCommandResult execute2D(const QString& commandId, const QVariantMap& params) override
    {
        executed2D.append(commandId);
        lastParams2D = params;
        CadUi::CadCommandResult result;
        result.mapped = true;
        result.handlerPresent = twoDHandlerPresent;
        if (twoDHandlerPresent)
        {
            result.route = twoDRoute;
            result.state = CadUi::CadCommandState::Started;
        }
        else
        {
            result.state = CadUi::CadCommandState::Unmapped;
        }
        return result;
    }

    bool has2DHandler(const QString&) const override { return twoDHandlerPresent; }

    bool isKnownCommand(const QString& commandId) const override { return knownCommands.contains(commandId); }

    CommandUiSnapshotBase snapshot2D() const override { return {}; }

#if BUILD_UI3D
    CadUi::CadCommandResult execute3D(const QString& commandId, const QVariantMap& params) override
    {
        executed3D.append(commandId);
        lastParams3D = params;
        CadUi::CadCommandResult result;
        result.mapped = threeDHandlerPresent;
        result.handlerPresent = threeDHandlerPresent;
        result.state = threeDHandlerPresent ? CadUi::CadCommandState::Started
                                            : CadUi::CadCommandState::Unmapped;
        return result;
    }

    bool has3DHandler(const QString&) const override { return threeDHandlerPresent; }
    CommandUiSnapshot3D snapshot3D() const override { return {}; }
#endif

    void setActiveToolHandler(CadUi::ICommandExecutor::ActiveToolHandler) override {}

    QStringList executed2D;
    QStringList executed3D;
    QStringList knownCommands{ QStringLiteral("edit.undo") };
    QVariantMap lastParams2D;
    QVariantMap lastParams3D;
    bool twoDHandlerPresent = true;
    bool threeDHandlerPresent = false;
    CadUi::CadCommandRoute twoDRoute = CadUi::CadCommandRoute::Menu;
};

class FakeFiles final : public CadUi::IImportExport
{
public:
    CadUi::ImportResult importFiles(const QStringList&) override { return {}; }
    QStringList importableExtensions(const QString&) const override { return {}; }
    CadUi::ImportResult importFile(const QString&, const CadUi::FileImportOptions&) override { return {}; }
    CadUi::ImportResult importImageAt(const QString&, double, double) override { return {}; }
    bool isImageExtension(const QString&) const override { return false; }

    CadUi::ImportResult importFileWithProgress(const QString& path, const CadUi::FileImportOptions& options,
        QWidget*) override
    {
        return importFile(path, options);
    }

    bool dispatchImportCommand(const QString& commandId, QWidget*) override
    {
        dispatched.append(commandId);
        return true;
    }

    void setPostImportCallbacks(WorkbenchSwitchCallback, ViewportFitCallback) override {}

    QStringList dispatched;
};

class FakeServices final : public CadUi::Services
{
public:
    FakeServices()
        : m_executor(&executor)
        , m_files(&fakeFiles)
    {
    }

    CadUi::IDocumentService& documents() override { return m_null.documents(); }
    ISelectionService& selection() override { return m_null.selection(); }
    CadUi::IPropertyTarget& properties() override { return m_null.properties(); }
    CadUi::IEditHistory& history() override { return m_null.history(); }
    CadUi::IImportExport& files() override { return *m_files; }
    CadUi::IViewService& view() override { return m_null.view(); }
    CadUi::ISafetyService& safety() override { return m_null.safety(); }
    CadUi::ILaserJobService& laserJobs() override { return m_null.laserJobs(); }
    CadUi::IKitFactory& kit() override { return m_null.kit(); }
    AA::ICommandCatalog& commandCatalog() override { return m_null.commandCatalog(); }
    AA::ICommandInvoker& commandInvoker() override { return m_null.commandInvoker(); }
    AA::ICommandState& commandState() override { return m_null.commandState(); }
    CadUi::ICommandExecutor& commandExecutor() override { return *m_executor; }
    CadUi::ILayerService& layers() override { return m_null.layers(); }
    CadUi::ISelectionEvents& selectionEvents() override { return m_null.selectionEvents(); }
    CadUi::IAlgorithmHost& algorithms() override { return m_null.algorithms(); }
    CadUi::IMultiDocumentHost& multiDocument() override { return m_null.multiDocument(); }
    CadUi::ISceneBinding& sceneBinding() override { return m_null.sceneBinding(); }
    CadUi::ISceneTree2D& sceneTree2D() override { return m_null.sceneTree2D(); }
    CadUi::ISceneTreeEvents2D& sceneTreeEvents2D() override { return m_null.sceneTreeEvents2D(); }
    CadUi::ISceneTree3D& sceneTree3D() override { return m_null.sceneTree3D(); }
    CadUi::ISceneTreeEvents3D& sceneTreeEvents3D() override { return m_null.sceneTreeEvents3D(); }

    FakeExecutor executor;
    FakeFiles fakeFiles;

private:
    CadUi::NullServices m_null;
    CadUi::ICommandExecutor* m_executor = nullptr;
    CadUi::IImportExport* m_files = nullptr;
};
}  // namespace

class OperationCommandSinkTest final : public QObject
{
    Q_OBJECT

private slots:
    void twoDMenuCommandUsesCommandExecutor()
    {
        FakeServices services;
        services.executor.twoDHandlerPresent = true;
        services.executor.twoDRoute = CadUi::CadCommandRoute::Menu;

        Apr::OperationCommandSink sink;
        sink.setServices(&services);
        sink.setThreeD(false);
        sink.dispatch(QStringLiteral("edit.undo"), { { QStringLiteral("origin"), QStringLiteral("test") } });

        QCOMPARE(services.executor.executed2D.size(), qsizetype(1));
        QCOMPARE(services.executor.executed2D.first(), QStringLiteral("edit.undo"));
        QCOMPARE(services.executor.lastParams2D.value(QStringLiteral("origin")).toString(), QStringLiteral("test"));
#if BUILD_UI3D
        QVERIFY(services.executor.executed3D.isEmpty());
#endif
    }

#if BUILD_UI3D
    void threeDHandlerWinsWithoutTwoDFallback()
    {
        FakeServices services;
        services.executor.threeDHandlerPresent = true;

        Apr::OperationCommandSink sink;
        sink.setServices(&services);
        sink.setThreeD(true);
        sink.dispatch(QStringLiteral("edit.undo"));

        QCOMPARE(services.executor.executed3D.size(), qsizetype(1));
        QVERIFY(services.executor.executed2D.isEmpty());
    }

    void threeDMissDoesNotRunHiddenTwoDCommand()
    {
        FakeServices services;
        services.executor.threeDHandlerPresent = false;

        Apr::OperationCommandSink sink;
        sink.setServices(&services);
        sink.setThreeD(true);
        sink.dispatch(QStringLiteral("edit.undo"));

        QVERIFY(services.executor.executed2D.isEmpty());
    }

    void missingTwoDHandlerStillFallsBackToThreeD()
    {
        FakeServices services;
        services.executor.twoDHandlerPresent = false;
        services.executor.threeDHandlerPresent = true;

        Apr::OperationCommandSink sink;
        sink.setServices(&services);
        sink.setThreeD(false);
        sink.dispatch(QStringLiteral("edit.undo"));

        QCOMPARE(services.executor.executed2D.size(), qsizetype(1));
        QCOMPARE(services.executor.executed3D.size(), qsizetype(1));
    }
#endif

    void menuRouteStopsFallbackAndImportUsesFiles()
    {
        FakeServices services;
        services.executor.twoDHandlerPresent = true;
        services.executor.twoDRoute = CadUi::CadCommandRoute::Menu;
        services.executor.threeDHandlerPresent = true;

        Apr::OperationCommandSink sink;
        sink.setServices(&services);
        sink.setThreeD(false);
        sink.dispatch(QStringLiteral("edit.undo"));

#if BUILD_UI3D
        QVERIFY(services.executor.executed3D.isEmpty());
#endif
        QVERIFY(services.fakeFiles.dispatched.isEmpty());

        sink.dispatch(QStringLiteral("file.import_dxf"));
        QCOMPARE(services.fakeFiles.dispatched.size(), qsizetype(1));
        QCOMPARE(services.fakeFiles.dispatched.first(), QStringLiteral("file.import_dxf"));
        QCOMPARE(services.executor.executed2D.size(), qsizetype(1));
    }

    void workbenchSwitchCommandsUseHostCallback()
    {
        FakeServices services;
        QStringList switches;
        Apr::OperationCommandSink sink;
        sink.setServices(&services);
        sink.setWorkbenchSwitch([&switches](const QString& commandId) { switches.append(commandId); });

        sink.dispatch(QStringLiteral("view.switch_to_3d"));
        QCOMPARE(switches.size(), qsizetype(1));
        QCOMPARE(switches.first(), QStringLiteral("view.switch_to_3d"));

        sink.dispatch(QStringLiteral("edit.undo"));
#if BUILD_UI3D
        QCOMPARE(services.executor.executed3D.size(), qsizetype(1));
#else
        QCOMPARE(services.executor.executed2D.size(), qsizetype(1));
#endif
    }

    void isRegisteredUsesServicesAndShellCommands()
    {
        FakeServices services;
        Apr::OperationCommandSink sink;
        QVERIFY(sink.isRegistered(QStringLiteral("theme.dark")));
        QVERIFY(sink.isRegistered(QStringLiteral("file.import_dxf")));
        QVERIFY(!sink.isRegistered(QStringLiteral("edit.undo")));

        sink.setServices(&services);
        QVERIFY(sink.isRegistered(QStringLiteral("edit.undo")));
        QVERIFY(!sink.isRegistered(QStringLiteral("missing.command")));
    }
};

QTEST_MAIN(OperationCommandSinkTest)
#include "tstOperationCommandSink.moc"
