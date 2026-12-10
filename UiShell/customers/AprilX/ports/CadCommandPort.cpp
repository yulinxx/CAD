#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadCommandPort.h"

#include <QApplication>
#include <QFileDialog>

#include "Import/ImportOptions.h"
#include "Import/ImportResult.h"
#include "Import/ImportService.h"
#include "Log/AprLogger.h"
#include "UI2D/Operation/CommandCatalog.h"
#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Operation/OperationRouting.h"
#include "ports/CadDocumentViewportFactory.h"
#include "ports/ICadViewport.h"

#if BUILD_UI3D
#include "UI3D/Operation/CommandCatalog3D.h"
#include "UI3D/Operation/OperationBus3D.h"
#include "UI3D/Operation/OperationDispatch3D.h"
#endif

namespace
{
    struct ImportSpec
    {
        const char* command;
        const char* title;
        const char* filter;
    };

    const ImportSpec* findImportSpec(const QString& commandId)
    {
        // 与 April OperationCommandSink 相同的导入命令表（文件服务同一入口）。
        static const ImportSpec specs[] = {
            { "file.import_all", "Import", "All Supported (*.*)" },
            { "file.import_model", "Import 3D Model", "3D Models (*.obj *.stl *.step *.stp *.iges *.igs)" },
            { "file.import_dxf", "Import DXF", "DXF (*.dxf)" },
            { "file.import_plt", "Import PLT", "PLT (*.plt *.hpgl)" },
            { "file.import_svg", "Import SVG", "SVG (*.svg)" },
            { "file.import_pdf", "Import PDF", "PDF (*.pdf)" },
            { "file.import_ai", "Import AI", "AI (*.ai)" },
            { "file.import_ug", "Import UG", "UG (*.prt)" },
            { "file.import_image", "Import Image", "Images (*.png *.jpg *.jpeg *.bmp *.gif *.tif *.tiff *.webp)" },
            { "file.import_step", "Import STEP", "STEP (*.step *.stp)" },
            { "file.import_obj", "Import OBJ", "OBJ (*.obj)" },
            { "file.import_stl", "Import STL", "STL (*.stl)" },
        };
        for (const ImportSpec& spec : specs)
        {
            if (commandId == QLatin1String(spec.command))
                return &spec;
        }
        return nullptr;
    }
}  // namespace

namespace AprX
{
    bool CadCommandPort::tryDispatchImport(const QString& commandId)
    {
        if (!m_importService)
            return false;
        const ImportSpec* spec = findImportSpec(commandId);
        if (!spec)
            return false;
        const QString path = QFileDialog::getOpenFileName(
            QApplication::activeWindow(), QString::fromUtf8(spec->title), QString(), QString::fromUtf8(spec->filter));
        if (path.isEmpty())
            return true;   // 用户取消也算已处理
        ImportOptions opts;
        opts.importAsNewDocument = false;
        opts.autoFit = true;
        const ImportResult result = m_importService->importFile(path, opts);
        if (!result.success)
            APR_WARNF("[AprilX/CadCommandPort] Import failed: %s", result.message.toUtf8().constData());
        return true;
    }

    bool CadCommandPort::dispatch(const QString& commandId, const QVariantMap& params)
    {
        const bool want3D = params.value(QStringLiteral("kind")).toString() == QLatin1String("3D");

        // 工具切换直达视口（April 的 DrawToolSwitchRegistry 同职责）：只对该文档的视口生效。
        if (commandId.startsWith(QLatin1String("tool.")) && m_viewportFactory)
        {
            if (ICadViewport* viewport = m_viewportFactory->viewportForDocument(
                    params.value(QStringLiteral("documentId")).toString()))
            {
                if (viewport->setActiveTool(commandId))
                    return true;
            }
        }

#if BUILD_UI3D
        if (want3D && m_bus3D)
        {
            const OperationId3D op3d = CommandCatalog3D::operationForCommandId(commandId);
            if (op3d != OperationId3D::None && m_bus3D->hasOperation(op3d))
            {
                runOperation3D(m_bus3D, op3d, OperationSource3D::Menu, params);
                return true;
            }
        }
#endif
        // 3D 文档下没有 3D 对应的命令不能落到 2D 场景上（与 April 同规则）；导入除外。
        if (want3D)
            return tryDispatchImport(commandId);

        if (!m_bus)
        {
#if BUILD_UI3D
            if (m_bus3D)
            {
                const OperationId3D op3d = CommandCatalog3D::operationForCommandId(commandId);
                if (op3d != OperationId3D::None && m_bus3D->hasOperation(op3d))
                {
                    runOperation3D(m_bus3D, op3d, OperationSource3D::Menu, params);
                    return true;
                }
            }
#endif
            return tryDispatchImport(commandId);
        }

        // 与旧 Workbench2D::dispatchCommand 同一条路径：先按 MenuActionId 路由（不丢旋转/对齐参数）。
        const UI::MenuActionId menuId = CommandCatalog::menuIdForCommandId(commandId);
        if (menuId != static_cast<UI::MenuActionId>(0))
        {
            OperationRouting::dispatch(menuId, m_bus, OperationSource::Menu, params);
            return true;
        }
        const OperationId operation = CommandCatalog::operationForCommandId(commandId);
        if (operation == OperationId::None)
            return tryDispatchImport(commandId);
        m_bus->run(operation, params, OperationSource::Menu);
        return true;
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
