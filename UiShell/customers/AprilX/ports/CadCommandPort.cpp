#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadCommandPort.h"

#include <QApplication>
#include <QFileDialog>
#include <QSet>

#include "Log/AprLogger.h"
#include "UI2D/Operation/CommandCatalog.h"
#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Operation/OperationRouting.h"
#include "ports/DocumentSceneStore.h"
#include "ports/DocumentExportBinding.h"

#if BUILD_UI3D
#include "ports/Viewport3DServices.h"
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
    bool CadCommandPort::isConnected() const
    {
        return m_connected && m_sceneStore != nullptr;
    }

    bool CadCommandPort::tryDispatchImport(const QString& commandId, const QVariantMap& params)
    {
        const ImportSpec* spec = findImportSpec(commandId);
        if (!spec)
            return false;
        const QString documentId = params.value(QStringLiteral("documentId")).toString();
        DocumentSceneStore* store = m_sceneStore;
        DocumentSceneContext* ctx = store ? store->find(documentId) : nullptr;
        if (!ctx || !ctx->operationBindings2D || !ctx->lifecycle)
            return false;
        const QString path = QFileDialog::getOpenFileName(
            QApplication::activeWindow(), QString::fromUtf8(spec->title), QString(), QString::fromUtf8(spec->filter));
        if (path.isEmpty())
            return true;   // 用户取消也算已处理
        if (!ctx->lifecycle->beginSynchronousOperation())
            return false;
        struct CloseGuard
        {
            DocumentLifecycle* lifecycle;
            ~CloseGuard() { lifecycle->endSynchronousOperation(); }
        } closeGuard{ctx->lifecycle};
        QString error;
        if (!ctx->operationBindings2D->importFile(path, &error) && !error.isEmpty())
            APR_WARNF("[AprilX/CadCommandPort] Import failed: %s", error.toUtf8().constData());
        return true;
    }

    bool CadCommandPort::tryDispatchExport(const QString& commandId, const QVariantMap& params,
        const QString& documentId, bool want3D)
    {
        if (commandId != QStringLiteral("file.export"))
            return false;
        if (params.value(QStringLiteral("filePath")).toString().isEmpty())
            return false;
        DocumentSceneContext* ctx = m_sceneStore ? m_sceneStore->find(documentId) : nullptr;
#if BUILD_UI3D
        if (ctx && want3D)
            ctx = m_sceneStore->ensure3D(documentId);
#endif
        if (!ctx || !ctx->exportBinding || !ctx->lifecycle
            || !ctx->lifecycle->beginSynchronousOperation())
            return false;

        struct CloseGuard
        {
            DocumentLifecycle* lifecycle;
            ~CloseGuard() { lifecycle->endSynchronousOperation(); }
        } closeGuard{ctx->lifecycle};

        DocumentExportRequest request;
        request.filePath = params.value(QStringLiteral("filePath")).toString();
        request.threeD = want3D;
        request.selectionOnly = params.value(QStringLiteral("selectionOnly")).toBool();
        request.overwrite = params.value(QStringLiteral("overwrite")).toBool();
        if (request.filePath.isEmpty())
            return false; // 文件选择由 QML/对话框层负责；此处不弹模态框，也不猜测路径。

        ctx->exportBinding->exportFile(request, [](bool success, const QString& message) {
            if (!success)
                APR_WARNF("[AprilX/CadCommandPort] Export failed: %s", message.toUtf8().constData());
        });
        return true;
    }

    bool CadCommandPort::dispatch(const QString& commandId, const QVariantMap& params)
    {
        static const QSet<QString> unsupportedPersistence = {
            QStringLiteral("file.new"), QStringLiteral("file.new_scene"),
            QStringLiteral("file.open"), QStringLiteral("file.save"), QStringLiteral("file.save_as"),
            QStringLiteral("file.open_recent")
        };
        if (unsupportedPersistence.contains(commandId))
        {
            APR_WARNF("[AprilX/CadCommandPort] Persistence command is unavailable in this batch: %s",
                commandId.toUtf8().constData());
            return false;
        }

        const bool want3D = params.value(QStringLiteral("kind")).toString() == QLatin1String("3D");
        const QString documentId = params.value(QStringLiteral("documentId")).toString();
        DocumentSceneStore* store = m_sceneStore;
        if (documentId.isEmpty() || !store || !store->identityContains(documentId)
            || store->isClosing(documentId))
            return false;

        static const QSet<QString> viewCommands = {
            QStringLiteral("view.zoom_in"), QStringLiteral("view.zoom_out"),
            QStringLiteral("view.zoom_fit"), QStringLiteral("view.fit_all"),
            QStringLiteral("view.zoom_selection"), QStringLiteral("view.reset"),
            QStringLiteral("view.pan"), QStringLiteral("view.center_selection")
        };
        if (viewCommands.contains(commandId)
            && (store->activeDocumentId() != documentId || want3D))
        {
            // 视图命令只服务用户当前看到的 2D 视口，后台标签不能改变活动视图。
            return false;
        }

        DocumentSceneContext* ctx = store->find(documentId);
        if (commandId == QStringLiteral("file.export"))
            return tryDispatchExport(commandId, params, documentId, want3D);

        // 工具切换直达视口（April 的 DrawToolSwitchRegistry 同职责）：只对该文档的视口生效。
        if (commandId.startsWith(QLatin1String("tool.")) && m_toolCommandHandler
            && m_toolCommandHandler(documentId, commandId))
        {
            return true;
        }

#if BUILD_UI3D
        if (want3D)
        {
            ctx = store->ensure3D(documentId);
            if (!ctx || !ctx->services3D || !ctx->services3D->operationBus())
                return false;
            OperationBus3D* bus = ctx->services3D->operationBus();
            const OperationId3D operation = CommandCatalog3D::operationForCommandId(commandId);
            if (operation != OperationId3D::None && bus->hasOperation(operation))
            {
                runOperation3D(bus, operation, OperationSource3D::Menu, params);
                return true;
            }
            // 3D 维度没有对应命令时，只允许明确的导入命令；不得落到隐藏的 2D bus。
            if (commandId.startsWith(QLatin1String("file.import")))
                return tryDispatchImport(commandId, params);
            return false;
        }
#else
        if (want3D)
            return false;
#endif

        if (!ctx || !ctx->operationBus2D)
            return false;

        OperationBus* bus = ctx->operationBus2D.get();
        // 与旧 Workbench2D::dispatchCommand 同一条路径：先按 MenuActionId 路由（不丢旋转/对齐参数）。
        const UI::MenuActionId menuId = CommandCatalog::menuIdForCommandId(commandId);
        if (menuId != static_cast<UI::MenuActionId>(0))
        {
            OperationRouting::dispatch(menuId, bus, OperationSource::Menu, params);
            return true;
        }
        const OperationId operation = CommandCatalog::operationForCommandId(commandId);
        if (operation == OperationId::None)
        {
            // 只有明确的导入命令才能进入文件选择/导入；未知命令不得误触发导入对话框。
            if (commandId.startsWith(QLatin1String("file.import")))
                return tryDispatchImport(commandId, params);
            return false;
        }
        if (!bus->registry().has(operation))
            return false;
        bus->run(operation, params, OperationSource::Menu);
        return true;
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
