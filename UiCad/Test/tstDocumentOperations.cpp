#include <QtTest>

#include "Export/ExportDispatcher.h"
#include "Import/ImportDispatcher.h"
#include "Services/CompositionPorts.h"
#include "Services/NullServices.h"
#include "UI/Service/ViewCaptureService.h"
#include "UI2D/Manager/UnitManager.h"
#include "UiCad/Ports/DocumentOperations.h"
#include "UiCad/Services.h"

namespace
{
// 只用于验证 UiCad/Ports/DocumentOperations.h 的解析：所有域委托给空实现，
// 组合根出口返回哨兵对象。
class FakeServices final : public CadUi::Services, public CadUi::CompositionPorts
{
public:
    CadUi::IDocumentService& documents() override { return m_null.documents(); }
    ISelectionService& selection() override { return m_null.selection(); }
    CadUi::IPropertyTarget& properties() override { return m_null.properties(); }
    CadUi::IEditHistory& history() override { return m_null.history(); }
    CadUi::IImportExport& files() override { return m_null.files(); }
    CadUi::IViewService& view() override { return m_null.view(); }
    CadUi::ISafetyService& safety() override { return m_null.safety(); }
    CadUi::ILaserJobService* laserJobs() override { return m_null.laserJobs(); }
    CadUi::IKitFactory& kit() override { return m_null.kit(); }
    AA::ICommandCatalog& commandCatalog() override { return m_null.commandCatalog(); }
    AA::ICommandInvoker& commandInvoker() override { return m_null.commandInvoker(); }
    AA::ICommandState& commandState() override { return m_null.commandState(); }
    CadUi::ICommandExecutor& commandExecutor() override { return m_null.commandExecutor(); }
    CadUi::ILayerService& layers() override { return m_null.layers(); }
    CadUi::ISelectionEvents& selectionEvents() override { return m_null.selectionEvents(); }
    CadUi::IAlgorithmHost& algorithms() override { return m_null.algorithms(); }
    CadUi::IMultiDocumentHost& multiDocument() override { return m_null.multiDocument(); }
    CadUi::ISceneBinding& sceneBinding() override { return m_null.sceneBinding(); }
    CadUi::ISceneTree2D& sceneTree2D() override { return m_null.sceneTree2D(); }
    CadUi::ISceneTreeEvents2D& sceneTreeEvents2D() override { return m_null.sceneTreeEvents2D(); }
    CadUi::ISceneTree3D& sceneTree3D() override { return m_null.sceneTree3D(); }
    CadUi::ISceneTreeEvents3D& sceneTreeEvents3D() override { return m_null.sceneTreeEvents3D(); }

    SceneDocument2D* document2D() override { return nullptr; }
    OperationBus* operationBus2D() override { return nullptr; }
    ISelectionService* selectionService() override { return nullptr; }
    Eg::SceneManager* sceneManager2D() override { return nullptr; }
    SceneEditService* sceneEditService2D() override { return nullptr; }
    LayerManager* layerManager() override { return nullptr; }
    LayerEditService* layerEditService() override { return nullptr; }
    QtLayerManagerBridge* layerManagerBridge() override { return nullptr; }
    ViewportActionHub* viewportActionHub() override { return nullptr; }
    Eg::EntityClipboard* clipboard2D() override { return nullptr; }
    ImportService* importService() override { return nullptr; }
    void setImportWorkbenchSwitchCallback(std::function<void(const QString&)>) override {}
    void setImportViewportFitCallback(std::function<void()>) override {}
    void setWorkbenchIdProvider(std::function<QString()>) override {}
    EmergencyStopController* emergencyStopController() override { return nullptr; }
    Eg::SceneManager3D* sceneManager3D() override { return nullptr; }

    UnitManager* unitManager() override { return &unitManagerValue; }
    Ui::ViewCaptureService* captureService() override { return &captureServiceValue; }
    ImportDispatcher* importDispatcher() override { return &importDispatcherValue; }
    ExportDispatcher* exportDispatcher() override { return &exportDispatcherValue; }

    UnitManager unitManagerValue;
    Ui::ViewCaptureService captureServiceValue;
    ImportDispatcher importDispatcherValue;
    ExportDispatcher exportDispatcherValue;

private:
    CadUi::NullServices m_null;
};
} // namespace

class TstDocumentOperations : public QObject
{
    Q_OBJECT
private slots:
    void nullServicesHaveNoDocumentOperations();
    void compositionPortsExposeDocumentOperations();
};

void TstDocumentOperations::nullServicesHaveNoDocumentOperations()
{
    CadUi::NullServices services;
    const CadUi::DocumentOperationServices operations =
        CadUi::documentOperationServices(services);
    QVERIFY(operations.unitManager == nullptr);
    QVERIFY(operations.captureService == nullptr);
    QVERIFY(operations.importDispatcher == nullptr);
    QVERIFY(operations.exportDispatcher == nullptr);
}

void TstDocumentOperations::compositionPortsExposeDocumentOperations()
{
    FakeServices services;
    const CadUi::DocumentOperationServices operations =
        CadUi::documentOperationServices(services);
    QCOMPARE(operations.unitManager, &services.unitManagerValue);
    QCOMPARE(operations.captureService, &services.captureServiceValue);
    QCOMPARE(operations.importDispatcher, &services.importDispatcherValue);
    QCOMPARE(operations.exportDispatcher, &services.exportDispatcherValue);
}

QTEST_MAIN(TstDocumentOperations)
#include "tstDocumentOperations.moc"
