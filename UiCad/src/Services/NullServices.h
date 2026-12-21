#pragma once

#include "UiCad/Laser.h"
#include "UiCad/Services.h"

namespace CadUi
{
// 未接线客户与测试使用的空服务聚合。
// 所有访问器都返回静态空对象：引用始终有效，NullServices 自身不判空。
class NullServices final : public Services
{
public:
    ~NullServices() override = default;

    IDocumentService& documents() override { return s_documents; }
    ISelectionService& selection() override { return s_selection; }
    IPropertyTarget& properties() override { return s_properties; }
    IEditHistory& history() override { return s_history; }
    IImportExport& files() override { return s_files; }
    IViewService& view() override { return s_view; }
    ISafetyService& safety() override { return s_safety; }
    ILaserJobService* laserJobs() override { return &s_laserJobs; }
    IKitFactory& kit() override { return s_kit; }
    AA::ICommandCatalog& commandCatalog() override { return s_commandCatalog; }
    AA::ICommandInvoker& commandInvoker() override { return s_commandInvoker; }
    AA::ICommandState& commandState() override { return s_commandState; }
    ICommandExecutor& commandExecutor() override { return s_commandExecutor; }
    ILayerService& layers() override { return s_layers; }
    ISelectionEvents& selectionEvents() override { return s_selectionEvents; }
    IAlgorithmHost& algorithms() override { return s_algorithms; }
    IMultiDocumentHost& multiDocument() override { return s_multiDocument; }
    ISceneBinding& sceneBinding() override { return s_sceneBinding; }
    ISceneTree2D& sceneTree2D() override { return s_sceneTree2D; }
    ISceneTreeEvents2D& sceneTreeEvents2D() override { return s_sceneTreeEvents2D; }
    ISceneTree3D& sceneTree3D() override { return s_sceneTree3D; }
    ISceneTreeEvents3D& sceneTreeEvents3D() override { return s_sceneTreeEvents3D; }

private:
    class NullDocumentService final : public IDocumentService
    {
    public:
        int currentDocumentId() const override { return -1; }
        std::unique_ptr<IDocumentSubscription> subscribeSceneChanged(std::function<void()>) override { return {}; }
        QObject* changeNotifier() override { return nullptr; }
        IDocumentChangeStream* changeStream() override { return nullptr; }
    };

    class NullSelectionService final : public ISelectionService
    {
    public:
        void visitSelectedIds(SelectedIdVisitor, void*) const override {}
        bool isSelected(const char*) const override { return false; }
        void select(const char*) override {}
        void selectMultiple(const char* const*, size_t) override {}
        void deselect(const char*) override {}
        void clear() override {}
        void toggle(const char*) override {}
    };

    class NullPropertyTarget final : public IPropertyTarget
    {
    public:
        PropertyModel buildPropertyModel(const QStringList&) const override { return PropertyModel{}; }
        void refresh() override {}
        std::shared_ptr<IPropertyEditTarget> createEditTarget(const QStringList&) override { return {}; }
    };

    class NullEditHistory final : public IEditHistory
    {
    public:
        bool canUndo() const override { return false; }
        bool canRedo() const override { return false; }
        void undo() override {}
        void redo() override {}
        std::unique_ptr<IEditHistorySubscription> subscribeChanged(std::function<void()>) override { return {}; }
    };

    class NullImportExport final : public IImportExport
    {
    public:
        ImportResult importFiles(const QStringList&) override { return ImportResult{}; }
        QStringList importableExtensions(const QString&) const override { return {}; }
        ImportResult importFile(const QString&, const FileImportOptions&) override { return ImportResult{}; }
        ImportResult importImageAt(const QString&, double, double) override { return ImportResult{}; }
        bool isImageExtension(const QString&) const override { return false; }
        ImportResult importFileWithProgress(const QString& path, const FileImportOptions& options, QWidget*) override
        {
            return importFile(path, options);
        }
        bool dispatchImportCommand(const QString&, QWidget*) override { return false; }
        void setPostImportCallbacks(WorkbenchSwitchCallback, ViewportFitCallback) override {}
    };

    class NullViewportFactory final : public CadPorts::IViewportFactory
    {
    public:
        std::unique_ptr<CadPorts::ICadViewport> create2D(QWidget* parent) override { (void)parent; return {}; }
        std::unique_ptr<CadPorts::ICadViewport> create3D(QWidget* parent) override { (void)parent; return {}; }
    };

    class NullViewService final : public IViewService
    {
    public:
        void refresh(int) override {}
        void applyView(const ViewRequest&) override {}
        CadPorts::IViewportFactory& viewportFactory() override { return s_viewportFactory; }
        void setContextMenuHandler2D(std::function<void(const QPoint&)>) override {}
        void setContextMenuHandler3D(std::function<void(const QPoint&)>) override {}
        bool isToggleEnabled(const QString&) const override { return false; }
        void handleAction(const QString&) override {}
        bool isAvailable() const override { return false; }
        bool isThreeD() const override { return false; }
        void setThreeD(bool) override {}
    };

    class NullSafetyService final : public ISafetyService
    {
    public:
        bool isReadOnly() const override { return false; }
        void setReadOnly(bool) override {}
        void triggerEmergencyStop() override {}
        bool isAvailable() const override { return false; }
        SafetyState state() const override { return SafetyState::Normal; }
        bool canConfirmReset() const override { return false; }
        bool confirmReset() override { return false; }
        bool isPhysicalResetObserved() const override { return false; }
        bool isMonitoringAvailable() const override { return false; }
        std::unique_ptr<ISafetySubscription> subscribeChanged(std::function<void()>) override { return {}; }
    };

    class NullLaserJobService final : public ILaserJobService
    {
    public:
        bool isAvailable() const override { return false; }
        bool startJob(const LaserJobRequest&, QString& error) override
        {
            error = QStringLiteral("Processing service is not connected.");
            return false;
        }
        bool pauseJob(QString& error) override
        {
            error = QStringLiteral("Processing service is not connected.");
            return false;
        }
        bool resumeJob(QString& error) override
        {
            error = QStringLiteral("Processing service is not connected.");
            return false;
        }
        bool abortJob(QString& error) override
        {
            error = QStringLiteral("Processing service is not connected.");
            return false;
        }
        bool isRunning() const override { return false; }
        bool isPaused() const override { return false; }
        void requestEmergencyStop() override {}
    };

    class NullKitFactory final : public IKitFactory
    {
    public:
        bool isAvailable() const override { return false; }
    };

    class NullCommandCatalog final : public AA::ICommandCatalog
    {
    public:
        const AA::CommandView* find(const QString&) const override { return nullptr; }
    };

    class NullCommandInvoker final : public AA::ICommandInvoker
    {
    public:
        void invoke(const QString&) override {}
    };

    class NullCommandState final : public AA::ICommandState
    {
    public:
        void queryState(const QString&, AA::CommandStatus& status) const override
        {
            status = AA::CommandStatus{};
        }
    };

    class NullCommandExecutor final : public ICommandExecutor
    {
    public:
        CadCommandResult execute2D(const QString&, const QVariantMap&) override { return {}; }
        bool has2DHandler(const QString&) const override { return false; }
        bool isKnownCommand(const QString&) const override { return false; }
        CommandUiSnapshotBase snapshot2D() const override { return {}; }
#if BUILD_UI3D
        CadCommandResult execute3D(const QString&, const QVariantMap&) override { return {}; }
        bool has3DHandler(const QString&) const override { return false; }
        CommandUiSnapshot3D snapshot3D() const override { return {}; }
#endif
        void setActiveToolHandler(ActiveToolHandler) override {}
    };

    class NullLayerService final : public ILayerService
    {
    public:
        std::unique_ptr<ILayerSubscription> subscribeChanged(std::function<void()>) override { return {}; }
        int currentLayerId() const override { return -1; }
        bool setCurrentLayer(int) override { return false; }
        bool applyLayerActivation(int) override { return false; }
        void openLayerManager(QWidget*) override {}
    };

    class NullSelectionEvents final : public ISelectionEvents
    {
    public:
        std::unique_ptr<ISelectionSubscription> subscribeSelectionChanged(std::function<void()>) override { return {}; }
        void notifySelectionChanged() override {}
    };

    class NullAlgorithmService final : public AA::IAlgorithmService
    {
    public:
        std::shared_ptr<AA::IAlgorithmTask> submit(const AA::AlgorithmRequest&,
                                                   ProgressHandler,
                                                   FinishedHandler) override
        {
            return {};
        }
    };

    class NullAlgorithmHost final : public IAlgorithmHost
    {
    public:
        AA::IAlgorithmService& service() override { return s_service; }
        AA::AlgorithmCatalog& catalog() override { return s_catalog; }
        bool registerCompute(const QString&, std::function<AA::AlgorithmResult(const AA::AlgorithmRequest&)>) override { return false; }
        bool registerContextCompute(const QString&, AlgorithmContextCompute) override { return false; }
        void setResultApplier(const QString&, AA::IResultApplier*) override {}
        void setDocumentRevisionSource(const QString&, AA::IDocumentRevisionSource*) override {}
        void setCallbackGuard(QObject*) override {}

    private:
        inline static NullAlgorithmService s_service;
        inline static AA::AlgorithmCatalog s_catalog;
    };

    class NullMultiDocumentHost final : public IMultiDocumentHost
    {
    public:
        QString createDocument() override { return {}; }
        bool closeDocument(const QString&) override { return false; }
        QStringList documentIds() const override { return {}; }
        QString activeDocumentId() const override { return {}; }
        bool activateDocument(const QString&) override { return false; }
        bool isThreeD(const QString&) const override { return false; }
        bool setThreeD(const QString&, bool) override { return false; }
        QWidget* createViewport(const QString&, QWidget*, const DocumentViewportCallbacks&) override { return nullptr; }
        void destroyViewport(const QString&, QWidget*) override {}
        CadPorts::ICadViewport* viewportForDocument(const QString&) const override { return nullptr; }
        void activateViewport(const QString&) override {}
        bool importFile(const QString&, const QString&, QString* error) override { if (error) *error = QStringLiteral("No document host."); return false; }
        void exportFile(const QString&, const DocumentExportRequest&, std::function<void(bool, const QString&)> completion) override { if (completion) completion(false, QStringLiteral("No document host.")); }
        CadCommandResult executeCommand(const QString&, const QString&, const QVariantMap&) override { return {}; }
        void setLifecycleCallbacks(DocumentLifecycleCallbacks) override {}
    };

    class NullSceneBinding final : public ISceneBinding
    {
    public:
        void setChangeHandler(ChangeHandler) override {}
        void refresh() override {}
        QVariantList sceneItems(const QString&) const override { return {}; }
        QVariantList propertyItems(const QString&) const override { return {}; }
        int selectedCount(const QString&) const override { return 0; }
        QString selectionSummary(const QString&) const override { return {}; }
        bool select(const QString&, const QString&, bool) override { return false; }
        bool setVisible(const QString&, const QString&, bool) override { return false; }
        bool setLocked(const QString&, const QString&, bool) override { return false; }
        bool rename(const QString&, const QString&, const QString&) override { return false; }
        bool setProperty(const QString&, const QString&, const QVariant&) override { return false; }
    };

    class NullSceneTree2D final : public ISceneTree2D
    {
    public:
        bool isAvailable() const override { return false; }
        std::uint64_t topologyRevision() const override { return 0; }
        std::uint64_t structureRevision() const override { return 0; }
        std::size_t entityCount() const override { return 0; }
        bool hasEntity(EntityId) const override { return false; }
        SceneTreeTopology2D buildTopology() const override { return {}; }
        SceneTreeRowMeta2D rowMeta(const SceneTreeRow2D&) const override { return {}; }
        QVector<SceneTreeRow2D> groupMembers(EntityId) const override { return {}; }
        void setVisible(EntityId, bool) override {}
    };

    class NullSceneTreeEvents2D final : public ISceneTreeEvents2D
    {
    public:
        std::unique_ptr<ISceneTreeSubscription> subscribeChanged(std::function<void()>) override { return {}; }
    };

    class NullSceneTree3D final : public ISceneTree3D
    {
    public:
        bool isAvailable() const override { return false; }
        SceneTreeModel3D buildModel() const override { return {}; }
        SceneTreeNode3D buildNode(EntityId) const override { return {}; }
        std::uint64_t structureRevision() const override { return 0; }
        std::uint64_t currentRevision() const override { return 0; }
        std::size_t entityCount() const override { return 0; }
        bool hasEntity(EntityId) const override { return false; }
        bool readChanges(std::uint64_t, SceneTreeChangeSet3D&) const override { return false; }
        void setVisible(EntityId, bool) override {}
    };

    class NullSceneTreeEvents3D final : public ISceneTreeEvents3D
    {
    public:
        std::unique_ptr<ISceneTreeSubscription> subscribeChanged(std::function<void()>) override { return {}; }
    };

    inline static NullSceneTree2D s_sceneTree2D;
    inline static NullSceneTreeEvents2D s_sceneTreeEvents2D;
    inline static NullSceneTree3D s_sceneTree3D;
    inline static NullSceneTreeEvents3D s_sceneTreeEvents3D;
    inline static NullDocumentService s_documents;
    inline static NullSelectionService s_selection;
    inline static NullPropertyTarget s_properties;
    inline static NullEditHistory s_history;
    inline static NullImportExport s_files;
    inline static NullViewportFactory s_viewportFactory;
    inline static NullViewService s_view;
    inline static NullSafetyService s_safety;
    inline static NullLaserJobService s_laserJobs;
    inline static NullKitFactory s_kit;
    inline static NullCommandCatalog s_commandCatalog;
    inline static NullCommandInvoker s_commandInvoker;
    inline static NullCommandState s_commandState;
    inline static NullCommandExecutor s_commandExecutor;
    inline static NullLayerService s_layers;
    inline static NullSelectionEvents s_selectionEvents;
    inline static NullAlgorithmHost s_algorithms;
    inline static NullMultiDocumentHost s_multiDocument;
    inline static NullSceneBinding s_sceneBinding;
};


} // namespace CadUi
