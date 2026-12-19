#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadCommandPort.h"

#include <QSet>

#include "UiCad/commands/CadCommandExecution.h"
#include "UiCad/Runtime.h"
#include "UiCad/Services.h"


namespace AprX
{
    void CadCommandPort::attach(CadUi::Runtime& runtime)
    {
        m_services = &runtime.services();
        m_connected = true;
        // B2：经 Services 的活动场景访问口取能力，不再持有 DocumentSceneStore。
        m_sceneAccess = &m_services->activeSceneAccess();
    }

    bool CadCommandPort::isConnected() const
    {
        return m_connected && (m_services != nullptr || m_sceneAccess != nullptr);
    }

    bool CadCommandPort::tryDispatchImport(const QString& commandId, const QVariantMap& params)
    {
        const CadPorts::ImportCommandSpec* spec = CadPorts::findImportCommandSpec(commandId);
        if (!spec)
            return false;
        const QString documentId = params.value(QStringLiteral("documentId")).toString();
        if (m_importDispatcher)
            return m_importDispatcher(commandId, params);
        if (!m_sceneAccess)
            return false;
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
        // B2：取 ctx/lifecycle 守卫/导入下沉到 UiCad 的 IActiveSceneAccess。
        QString error;
        if (!m_sceneAccess->importFileGuarded(documentId, path, &error) && !error.isEmpty())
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
