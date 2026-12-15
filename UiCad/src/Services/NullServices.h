#pragma once

#include "UiCad/Ports/LaserProcess.h"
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
    ILaserJobService& laserJobs() override { return s_laserJobs; }
    IKitFactory& kit() override { return s_kit; }
    AA::ICommandCatalog& commandCatalog() override { return s_commandCatalog; }
    AA::ICommandInvoker& commandInvoker() override { return s_commandInvoker; }
    AA::ICommandState& commandState() override { return s_commandState; }

private:
    class NullDocumentService final : public IDocumentService
    {
    public:
        int currentDocumentId() const override { return -1; }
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
    };

    class NullEditHistory final : public IEditHistory
    {
    public:
        bool canUndo() const override { return false; }
        bool canRedo() const override { return false; }
        void undo() override {}
        void redo() override {}
        QObject* changeNotifier() override { return nullptr; }
    };

    class NullImportExport final : public IImportExport
    {
    public:
        ImportResult importFiles(const QStringList&) override { return ImportResult{}; }
    };

    class NullViewService final : public IViewService
    {
    public:
        void refresh(int) override {}
        void applyView(const ViewRequest&) override {}
    };

    class NullSafetyService final : public ISafetyService
    {
    public:
        bool isReadOnly() const override { return false; }
        void setReadOnly(bool) override {}
    };

    class NullLaserJobService final : public ILaserJobService
    {
    public:
        bool isAvailable() const override { return false; }
        bool startJob(const Eg::SceneManager&, const LayerManager*, const LaserJobSpec&,
                      QString& error) override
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

    inline static NullDocumentService s_documents;
    inline static NullSelectionService s_selection;
    inline static NullPropertyTarget s_properties;
    inline static NullEditHistory s_history;
    inline static NullImportExport s_files;
    inline static NullViewService s_view;
    inline static NullSafetyService s_safety;
    inline static NullLaserJobService s_laserJobs;
    inline static NullKitFactory s_kit;
    inline static NullCommandCatalog s_commandCatalog;
    inline static NullCommandInvoker s_commandInvoker;
    inline static NullCommandState s_commandState;
};
} // namespace CadUi
