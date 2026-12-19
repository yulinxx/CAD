#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadCommandPort.h"

#include <QApplication>
#include <QFileDialog>
#include <QSet>

#include "UiCad/commands/CadCommandExecution.h"
#include "UI2D/Operation/OperationBus.h"
#include "ports/DocumentSceneStore.h"
#include "ports/DocumentExportBinding.h"
#include "UiCad/Runtime.h"
#include "UiCad/Services.h"
#include "UiCad/MultiDocWiring.h"

#if BUILD_UI3D
#include "UiCad/ports/Viewport3DServices.h"
#include "UI3D/Operation/OperationBus3D.h"
#endif


namespace AprX
{
    void CadCommandPort::attach(CadUi::Runtime& runtime)
    {
        m_services = &runtime.services();
        m_connected = true;
        // 兼容：从 MultiDocService 取回 store，供仍走 store-direct 的导入对话框/遗留路径使用。
        if (void* store = CadUi::multiDocumentStoreOpaque(*m_services))
            m_sceneStore = static_cast<DocumentSceneStore*>(store);
    }

    bool CadCommandPort::isConnected() const
    {
        return m_connected && (m_services != nullptr || m_sceneStore != nullptr);
    }

    bool CadCommandPort::tryDispatchImport(const QString& commandId, const QVariantMap& params)
    {
        const CadPorts::ImportCommandSpec* spec = CadPorts::findImportCommandSpec(commandId);
        if (!spec)
            return false;
        const QString documentId = params.value(QStringLiteral("documentId")).toString();
        DocumentSceneStore* store = m_sceneStore;
        DocumentSceneContext* ctx = store ? store->find(documentId) : nullptr;
        if (!ctx || !ctx->operationBindings2D || !ctx->lifecycle)
            return false;
        if (m_importDispatcher)
            return m_importDispatcher(commandId, params);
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
            qWarning().noquote() << "[AprilX/CadCommandPort] Import failed:" << error;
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
                qWarning().noquote() << "[AprilX/CadCommandPort] Export failed:" << message;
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
            qWarning().noquote() << "[AprilX/CadCommandPort] Persistence command is unavailable in this batch:" << commandId;
            return false;
        }

        const bool want3D = params.value(QStringLiteral("kind")).toString() == QLatin1String("3D");
        const QString documentId = params.value(QStringLiteral("documentId")).toString();

        // 已装配 UiCad Runtime 时优先走 MultiDocService（S3）。
        if (m_services)
        {
            if (documentId.isEmpty())
                return false;

            static const QSet<QString> viewCommands = {
                QStringLiteral("view.zoom_in"), QStringLiteral("view.zoom_out"),
                QStringLiteral("view.zoom_fit"), QStringLiteral("view.fit_all"),
                QStringLiteral("view.zoom_selection"), QStringLiteral("view.reset"),
                QStringLiteral("view.pan"), QStringLiteral("view.center_selection")
            };
            if (viewCommands.contains(commandId)
                && (m_services->multiDocument().activeDocumentId() != documentId || want3D))
                return false;

            if (commandId == QStringLiteral("file.export"))
            {
                const auto r = m_services->multiDocument().executeCommand(documentId, commandId, params);
                if (r.state == CadUi::CadCommandState::Succeeded)
                    return true;
                return false;
            }

            const QString toolName = CadPorts::toolNameForCommandId(commandId);
            if (!toolName.isEmpty() && !want3D && m_toolCommandHandler
                && m_toolCommandHandler(documentId, toolName))
                return true;

            // 导入：无 filePath 时走对话框（QML/上层未提供路径的兼容路径）。
            if (commandId.startsWith(QLatin1String("file.import")) && params.value(QStringLiteral("filePath")).toString().isEmpty())
                return tryDispatchImport(commandId, params);

            const auto r = m_services->multiDocument().executeCommand(documentId, commandId, params);
            if (r.state == CadUi::CadCommandState::Unmapped)
            {
                if (commandId.startsWith(QLatin1String("file.import")))
                    return tryDispatchImport(commandId, params);
                return false;
            }
            return r.state == CadUi::CadCommandState::Succeeded;
        }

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

        // 工具切换优先直达该文档视口；命令 ID 先经目录解析为 ToolManager 注册名。
        // 视口尚未创建（后台标签）时仍允许走该文档 OperationBus 上的同名操作。
        const QString toolName = CadPorts::toolNameForCommandId(commandId);
        const bool isToolCommand = !toolName.isEmpty();
        if (isToolCommand && !want3D && m_toolCommandHandler
            && m_toolCommandHandler(documentId, toolName))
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
            // 通用 SEL 在 3D 中只退出变换 gizmo，不清除选择集；该操作没有独立菜单命令 ID。
            if (commandId == QLatin1String("tool.select")
                && bus->hasOperation(OperationId3D::Edit_TransformNone))
            {
                const OperationResult3D result = bus->run(
                    OperationId3D::Edit_TransformNone, OperationSource3D::Menu);
                return result.success;
            }
            const CadPorts::CadCommandResult result3d = CadPorts::executeSingle3D(commandId, bus, params);
            if (result3d.mapped && result3d.handlerPresent)
                return true;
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
        const QString routedCommandId = commandId == QLatin1String("view.fit_all")
            ? QStringLiteral("view.zoom_fit") : commandId;
        // 与旧 Workbench2D::dispatchCommand 同一条路径：先按 MenuActionId 路由（不丢旋转/对齐参数）。
        const CadPorts::CadCommandResult result2d = CadPorts::executeSingle2D(routedCommandId, bus, params,
            CadPorts::BareOperationPolicy::RequireHandler);
        if (isToolCommand)
            return result2d.handlerPresent && result2d.operationResult.success;
        if (result2d.route == CadPorts::CadCommandRoute::Menu
            || result2d.route == CadPorts::CadCommandRoute::Dialog)
            return true;
        if (result2d.state == CadPorts::CadCommandState::Unmapped)
        {
            // 只有明确的导入命令才能进入文件选择/导入；未知命令不得误触发导入对话框。
            if (commandId.startsWith(QLatin1String("file.import")))
                return tryDispatchImport(commandId, params);
            return false;
        }
        if (!result2d.handlerPresent)
            return false;
        return true;
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
