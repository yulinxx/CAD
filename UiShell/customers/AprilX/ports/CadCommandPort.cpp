#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadCommandPort.h"

#include <QSet>

#include "UiCad/commands/CadCommandExecution.h"
#include "ports/DocumentSceneStore.h"
#include "UiCad/Runtime.h"
#include "UiCad/Services.h"
#include "UiCad/MultiDocWiring.h"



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
        if (!m_importDialog)
        {
            // 不伪装成"用户取消"：漏接线要让上层知道命令未被处理。
            qWarning().noquote() << "[AprilX/CadCommandPort] import dialog callback not wired; refusing to prompt for"
                                 << commandId;
            return false;
        }
        const QString path = m_importDialog(spec->title, spec->filter);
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

        // 已装配 UiCad Runtime 时走 MultiDocService（S3）。
        if (!m_services)
            return false;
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
            return r.state == CadUi::CadCommandState::Succeeded;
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
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
