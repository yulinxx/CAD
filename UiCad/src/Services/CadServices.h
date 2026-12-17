#pragma once

#include <functional>
#include <memory>

#include "Services/CompositionPorts.h"
#include "UiCad/Ports/DefaultViewportFactory.h"
#include "Services/EditHistory.h"
#include "Services/FilesAdapter.h"
#include "Services/KitAdapter.h"
#include "Services/NullServices.h"
#include "Services/SafetyAdapter.h"
#include "Services/ViewAdapter.h"
#include "UiCad/Services.h"

class ApplicationCompositionRoot;

namespace AA
{
class IShellHost;
}

namespace CadUi
{
class CommandExecutor;
class LayerService;
class SelectionEvents;
class MultiDocumentHost;
class SceneBindingService;
class CadServices final : public Services,
                          public AA::ICommandInvoker,
                          public CompositionPorts
{
public:
    explicit CadServices(ApplicationCompositionRoot& root);
    ~CadServices() override;

    void setShellHost(AA::IShellHost* shellHost);

    IDocumentService& documents() override;
    ISelectionService& selection() override;
    IPropertyTarget& properties() override;
    IEditHistory& history() override;
    IImportExport& files() override;
    IViewService& view() override;
    ISafetyService& safety() override;
    ILaserJobService& laserJobs() override;
    IKitFactory& kit() override;
    AA::ICommandCatalog& commandCatalog() override;
    AA::ICommandInvoker& commandInvoker() override;
    AA::ICommandState& commandState() override;
    ICommandExecutor& commandExecutor() override;
    ILayerService& layers() override;
    ISelectionEvents& selectionEvents() override;
    IAlgorithmHost& algorithms() override;
    IMultiDocumentHost& multiDocument() override;
    ISceneBinding& sceneBinding() override;

    // AA::ICommandInvoker
    void invoke(const QString& commandId) override;
    void invokeWithArgs(const QString& commandId, const QJsonObject& args) override;

    // CompositionPorts（迁移期窄口）
    SceneDocument2D* document2D() override;
    OperationBus* operationBus2D() override;
    ISelectionService* selectionService() override;
    Eg::SceneManager* sceneManager2D() override;
    SceneEditService* sceneEditService2D() override;
    LayerManager* layerManager() override;
    LayerEditService* layerEditService() override;
    QtLayerManagerBridge* layerManagerBridge() override;
    ViewportActionHub* viewportActionHub() override;
    Eg::EntityClipboard* clipboard2D() override;
    ImportService* importService() override;
    void setImportWorkbenchSwitchCallback(std::function<void(const QString& workbenchId)> callback) override;
    void setImportViewportFitCallback(std::function<void()> callback) override;
    void setWorkbenchIdProvider(std::function<QString()> provider) override;
    EmergencyStopController* emergencyStopController() override;
    Eg::SceneManager3D* sceneManager3D() override;
    UnitManager* unitManager() override;
    Ui::ViewCaptureService* captureService() override;
    ImportDispatcher* importDispatcher() override;
    ExportDispatcher* exportDispatcher() override;

private:
    class PropertyTarget;
    class DocumentService;
    class LaserJobService;
    class AlgorithmHost;

    std::function<void(const QString&)> m_importWorkbenchSwitch;
    std::function<void()> m_importViewportFit;

    ApplicationCompositionRoot& m_root;
    AA::IShellHost* m_shellHost{ nullptr };
    CadPorts::DefaultViewportFactory m_defaultViewportFactory;
    std::unique_ptr<DocumentService> m_documents;
    std::unique_ptr<LaserJobService> m_laserJobs;
    EditHistory m_history;
    std::unique_ptr<PropertyTarget> m_properties;
    ViewAdapter m_view;
    SafetyAdapter m_safety;
    FilesAdapter m_files;
    KitAdapter m_kit;
    std::unique_ptr<CommandExecutor> m_commandExecutor;
    std::unique_ptr<LayerService> m_layers;
    std::unique_ptr<SelectionEvents> m_selectionEvents;
    std::unique_ptr<AlgorithmHost> m_algorithms;
    std::unique_ptr<CadUi::MultiDocumentHost> m_multiDocument;
    std::unique_ptr<CadUi::SceneBindingService> m_sceneBinding;
    NullServices m_fallback;
};
} // namespace CadUi
