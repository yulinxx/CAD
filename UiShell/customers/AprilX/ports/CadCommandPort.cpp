#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadCommandPort.h"

#include <QFileInfo>
#include <QSet>

#include "UiCad/commands/CadCommandExecution.h"
#include "UiCad/Runtime.h"
#include "UiCad/Services.h"


namespace AprX
{
    void CadCommandPort::attach(CadUi::Runtime& runtime)
    {
        m_services = &runtime.services();
        // B2：经 Services 的活动场景访问口取能力，不再持有 DocumentSceneStore。
        m_sceneAccess = &m_services->activeSceneAccess();
    }

    bool CadCommandPort::isConnected() const
    {
        return m_services != nullptr || m_sceneAccess != nullptr;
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
        QString path = params.value(QStringLiteral("filePath")).toString();
        if (path.isEmpty())
        {
            if (!m_importDialog)
            {
                // 不伪装成"用户取消"：漏接线要让上层知道命令未被处理。
                qWarning().noquote() << "[AprilX/CadCommandPort] import dialog callback not wired; refusing to prompt for"
                                     << commandId;
                return false;
            }
            path = m_importDialog(spec->title, spec->filter);
            if (path.isEmpty())
                return true;   // 用户取消也算已处理
        }
        // B2：取 ctx/lifecycle 守卫/导入下沉到 UiCad 的 IActiveSceneAccess。
        // 位图没有读取器：与拖放同一条判据分流到图片导入（仅 2D 文档）。
        QString error;
        bool ok = false;
        QString workbenchId;
        const QString suffix = QFileInfo(path).suffix().toLower();
        const bool isImage = m_services && m_services->files().isImageExtension(suffix);
        if (isImage)
        {
            ok = m_sceneAccess->importImageAtGuarded(documentId, path, 0.0, 0.0, &error);
            if (ok)
                workbenchId = QStringLiteral("2D");
        }
        else
        {
            ok = m_sceneAccess->importFileGuarded(documentId, path, &error, &workbenchId);
        }
        if (!ok && !error.isEmpty())
            qWarning().noquote() << "[AprilX/CadCommandPort] Import failed:" << error;
        if (ok && m_postImport)
            m_postImport(documentId, workbenchId);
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

        // 导入：统一经 tryDispatchImport（无 filePath 时弹对话框；位图分流到图片导入）。
        if (commandId.startsWith(QLatin1String("file.import")))
            return tryDispatchImport(commandId, params);

        const auto r = m_services->multiDocument().executeCommand(documentId, commandId, params);
        if (r.state == CadUi::CadCommandState::Unmapped)
            return false;
        return r.state == CadUi::CadCommandState::Succeeded;
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
