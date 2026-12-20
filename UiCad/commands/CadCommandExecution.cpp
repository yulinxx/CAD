#include "CadCommandExecution.h"

#include <QLatin1String>

#include "UI2D/Operation/CommandCatalog.h"
#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Operation/OperationRouting.h"

#if BUILD_UI3D
#include "UI3D/Operation/CommandCatalog3D.h"
#include "UI3D/Operation/OperationBus3D.h"
#include "UI3D/Operation/OperationDispatch3D.h"
#endif

namespace CadPorts
{
    namespace
    {
        CadCommandResult makeMappedResult(CadCommandRoute route, OperationId operation, bool handlerPresent)
        {
            CadCommandResult result;
            result.route = route;
            result.mapped = true;
            result.operationId = static_cast<int>(operation);
            result.handlerPresent = handlerPresent;
            result.state = handlerPresent ? CadCommandState::Failed : CadCommandState::NoHandler;
            return result;
        }

        void copyOperationResult(CadCommandResult& target, const Cmd::OperationResultBase& source)
        {
            target.operationResult.success = source.success;
            target.operationResult.message = source.message;
            target.operationResult.phase = source.phase;
            target.operationResult.flags = source.flags;
            target.operationResult.errorCode = source.errorCode;
        }

        void classifyExecuted(CadCommandResult& result, const Cmd::OperationResultBase& operationResult)
        {
            copyOperationResult(result, operationResult);
            if (!result.handlerPresent)
            {
                result.state = CadCommandState::NoHandler;
                return;
            }
            if (operationResult.canceled())
            {
                result.state = CadCommandState::Canceled;
                return;
            }
            if (operationResult.phase == Cmd::OperationPhase::Started)
            {
                result.state = CadCommandState::Started;
                return;
            }
            result.state = operationResult.success ? CadCommandState::Succeeded : CadCommandState::Failed;
        }
    }  // namespace

    const ImportCommandSpec* importCommandSpecs(std::size_t& count)
    {
        static const ImportCommandSpec specs[] = {
            { "file.import_all", "Import", "All Supported (*.*)" },
            { "file.import_model", "Import 3D Model", "3D Models (*.obj *.stl *.step *.stp *.apr3d)" },
            { "file.import_dxf", "Import DXF", "DXF (*.dxf)" },
            { "file.import_plt", "Import PLT", "PLT (*.plt *.hpgl)" },
            { "file.import_svg", "Import SVG", "SVG (*.svg *.svgz)" },
            { "file.import_pdf", "Import PDF", "PDF (*.pdf)" },
            { "file.import_ai", "Import AI", "AI (*.ai)" },
            { "file.import_ug", "Import UG", "UG (*.igs *.iges)" },
            { "file.import_image", "Import Image", "Images (*.png *.jpg *.jpeg *.bmp *.gif *.tif *.tiff *.webp *.tga)" },
            { "file.import_step", "Import STEP", "STEP (*.step *.stp)" },
            { "file.import_obj", "Import OBJ", "OBJ (*.obj)" },
            { "file.import_stl", "Import STL", "STL (*.stl)" },
        };
        count = sizeof(specs) / sizeof(specs[0]);
        return specs;
    }

    const ImportCommandSpec* findImportCommandSpec(const QString& commandId)
    {
        std::size_t count = 0;
        const ImportCommandSpec* specs = importCommandSpecs(count);
        for (std::size_t index = 0; index < count; ++index)
        {
            const ImportCommandSpec& spec = specs[index];
            if (commandId == QLatin1String(spec.command))
                return &spec;
        }
        return nullptr;
    }

    bool isImportCommand(const QString& commandId)
    {
        return findImportCommandSpec(commandId) != nullptr;
    }

    QString toolNameForCommandId(const QString& commandId)
    {
        if (const CommandEntry2D* entry = CommandCatalog::findByToolName(commandId))
            return QString::fromUtf8(entry->toolName);

        const OperationId operation = CommandCatalog::operationForCommandId(commandId);
        if (operation == OperationId::None)
            return {};
        const CommandEntry2D* entry = CommandCatalog::findByOperation(operation);
        return entry && entry->toolName ? QString::fromUtf8(entry->toolName) : QString();
    }

    QString commandIdForToolName(const QString& toolName)
    {
        const CommandEntry2D* entry = CommandCatalog::findByToolName(toolName);
        return entry && entry->shortcutId ? QString::fromUtf8(entry->shortcutId) : QString();
    }

    CadCommandResult executeSingle2D(const QString& commandId,
        OperationBus* bus,
        const QVariantMap& params,
        BareOperationPolicy barePolicy)
    {
        const UI::MenuActionId menuId = CommandCatalog::menuIdForCommandId(commandId);
        const OperationId catalogOperation = CommandCatalog::operationForCommandId(commandId);

        if (menuId != static_cast<UI::MenuActionId>(0))
        {
            const OperationId routedOperation = OperationRouting::operationForMenu(menuId);
            const OperationId operation = catalogOperation != OperationId::None ? catalogOperation : routedOperation;
            CadCommandResult result = makeMappedResult(CadCommandRoute::Menu, operation,
                OperationRouting::hasHandler(bus, routedOperation));
            Cmd::OperationRoutingDetail detail;
            bool dialogPath = false;
            bool dialogAccepted = false;
            result.legacyRoutingResult = OperationRouting::dispatchDetailed(menuId, bus, OperationSource::Menu,
                params, detail, &dialogPath, &dialogAccepted);
            result.mapped = detail.mapped;
            result.operationId = static_cast<int>(routedOperation != OperationId::None ? routedOperation : operation);
            result.handlerPresent = detail.handlerPresent;
            result.busRunInvoked = detail.runInvoked;
            result.dialogAccepted = dialogAccepted;
            if (!detail.mapped)
                result.state = CadCommandState::Unmapped;

            if (dialogPath)
            {
                result.route = CadCommandRoute::Dialog;
                result.state = CadCommandState::Dialog;
                return result;
            }
            if (!bus)
            {
                result.state = CadCommandState::MissingBus;
                return result;
            }
            classifyExecuted(result, detail.result);
            return result;
        }

        if (catalogOperation == OperationId::None)
            return {};

        const bool handlerPresent = OperationRouting::hasHandler(bus, catalogOperation);
        CadCommandResult result = makeMappedResult(CadCommandRoute::BareOperation, catalogOperation, handlerPresent);
        if (!bus)
        {
            result.state = CadCommandState::MissingBus;
            return result;
        }
        if (!handlerPresent && barePolicy == BareOperationPolicy::RequireHandler)
            return result;

        result.busRunInvoked = true;
        const OperationResult operationResult = bus->run(catalogOperation, params, OperationSource::Menu);
        classifyExecuted(result, operationResult);
        return result;
    }

#if BUILD_UI3D
    CadCommandResult executeSingle3D(const QString& commandId, OperationBus3D* bus, const QVariantMap& params)
    {
        const OperationId3D operation = CommandCatalog3D::operationForCommandId(commandId);
        if (operation == OperationId3D::None)
            return {};

        const bool handlerPresent = bus && bus->hasOperation(operation);
        CadCommandResult result = makeMappedResult(CadCommandRoute::Operation3D, operation, handlerPresent);
        if (!bus)
        {
            result.state = CadCommandState::MissingBus;
            return result;
        }
        if (!handlerPresent)
            return result;

        result.busRunInvoked = true;
        const OperationResult3D operationResult = runOperation3D(bus, operation, OperationSource3D::Menu, params);
        classifyExecuted(result, operationResult);
        return result;
    }
#endif
}  // namespace CadPorts
