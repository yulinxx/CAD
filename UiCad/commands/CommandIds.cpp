#include "UiCad/CommandIds.h"

#include <QLatin1String>

#include "UI2D/Operation/CommandCatalog.h"

namespace CadUi
{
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
} // namespace CadUi
