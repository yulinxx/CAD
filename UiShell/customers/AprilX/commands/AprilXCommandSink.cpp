#include "AprilXCommandSink.h"

#include <QSet>

#include "UiShell/Assembly/IShellRuntime.h"
#include "UiShell/Contract/DialogRegistry.h"
#include "UiDialogs/AboutDialogs.h"

#include "laser/LaserJobController.h"
#include "model/DocumentManager.h"
#include "model/DocumentSession.h"
#include "ports/ICadCommandPort.h"
#include "UiCad/CommandIds.h"

namespace AprX
{
    AprilXCommandSink::AprilXCommandSink(QObject* parent)
        : QObject(parent)
    {
    }

    void AprilXCommandSink::setDocumentManager(DocumentManager* manager)
    {
        m_documents = manager;
        if (!m_documents)
            return;
        connect(m_documents, &DocumentManager::activeChanged, this,
            [this](int) { syncWorkbenchId(); });
        connect(m_documents, &DocumentManager::documentChanged, this,
            [this](const QString&) { syncWorkbenchId(); });
    }

    void AprilXCommandSink::setLaserController(LaserJobController* controller)
    {
        m_laser = controller;
    }

    void AprilXCommandSink::setCadPort(ICadCommandPort* port)
    {
        m_cadPort = port;
    }

    void AprilXCommandSink::setShellRuntime(AA::IShellRuntime* runtime)
    {
        m_runtime = runtime;
        syncWorkbenchId();
    }

    void AprilXCommandSink::syncWorkbenchId()
    {
        if (!m_runtime || !m_documents)
            return;
        DocumentSession* active = m_documents->activeDocument();
        m_runtime->setActiveWorkbenchId(
            active ? active->kindText() : QStringLiteral("2D"));
    }

    bool AprilXCommandSink::isShellCommand(const QString& commandId)
    {
        return commandId.startsWith(QLatin1String("theme."))
            || commandId.startsWith(QLatin1String("language."))
            || commandId == QLatin1String("help.about");
    }

    bool AprilXCommandSink::isLaserCommand(const QString& commandId)
    {
        return commandId.startsWith(QLatin1String("laser."));
    }

    bool AprilXCommandSink::isCadCommand(const QString& commandId)
    {
        return commandId.startsWith(QLatin1String("edit."))
            || commandId.startsWith(QLatin1String("tool."))
            || commandId.startsWith(QLatin1String("view."))
            || commandId.startsWith(QLatin1String("file."))
            || commandId.startsWith(QLatin1String("algo."))
            || commandId.startsWith(QLatin1String("model."));
    }

    bool AprilXCommandSink::isUnsupportedPersistenceCommand(const QString& commandId)
    {
        static const QSet<QString> unsupportedPersistence = {
            QStringLiteral("file.new"), QStringLiteral("file.new_scene"),
            QStringLiteral("file.open"), QStringLiteral("file.save"), QStringLiteral("file.save_as"),
            QStringLiteral("file.open_recent")
        };
        return unsupportedPersistence.contains(commandId);
    }

    QString AprilXCommandSink::themeIdOf(const QString& commandId) const
    {
        const QString name = commandId.mid(QStringLiteral("theme.").size());
        if (name == QLatin1String("dark"))
            return QStringLiteral("dark");
        if (name == QLatin1String("blue"))
            return QStringLiteral("blue");
        if (name == QLatin1String("slate"))
            return QStringLiteral("slate");
        if (name == QLatin1String("highcontrast"))
            return QStringLiteral("high_contrast");
        if (name == QLatin1String("system"))
            return QStringLiteral("system");
        return QStringLiteral("light");
    }

    bool AprilXCommandSink::dispatchShell(const QString& commandId)
    {
        if (!isShellCommand(commandId))
            return false;
        if (commandId.startsWith(QLatin1String("theme.")))
        {
            if (m_runtime)
                m_runtime->switchTheme(themeIdOf(commandId));
            return true;
        }
        if (commandId.startsWith(QLatin1String("language.")))
        {
            if (m_runtime)
                m_runtime->switchLanguage(commandId.mid(QStringLiteral("language.").size()));
            return true;
        }
        // help.about：对话框由外壳/共享工厂打开，sink 只发 commandId 约定（与 April 一致）。
        if (m_runtime)
            m_runtime->openDialog(QString::fromLatin1(AA::about::kAboutDlgId), nullptr);
        return true;
    }

    bool AprilXCommandSink::dispatchLaser(const QString& commandId)
    {
        if (!isLaserCommand(commandId))
            return false;
        if (commandId == QLatin1String("laser.preview") || commandId == QLatin1String("laser.preview_toolpath"))
        {
            if (m_laser)
                m_laser->preview();
            else
                emit statusMessage(QStringLiteral("Laser controller is not installed."));
            return true;
        }
        if (!m_laser)
        {
            emit statusMessage(QStringLiteral("Laser controller is not installed."));
            return true;
        }
        if (commandId == QLatin1String("laser.start_process") || commandId == QLatin1String("laser.start"))
            m_laser->start();
        else if (commandId == QLatin1String("laser.pause_process") || commandId == QLatin1String("laser.pause"))
            m_laser->pause();
        else if (commandId == QLatin1String("laser.resume_process") || commandId == QLatin1String("laser.resume"))
            m_laser->resume();
        else if (commandId == QLatin1String("laser.stop_process") || commandId == QLatin1String("laser.stop"))
            m_laser->stop();
        else if (commandId == QLatin1String("laser.emergency_stop"))
            m_laser->emergencyStop();
        else if (commandId == QLatin1String("laser.reset_error"))
            m_laser->resetError();
        else
            emit statusMessage(QStringLiteral("Unknown laser command: %1").arg(commandId));
        return true;
    }

    bool AprilXCommandSink::dispatchDocument(const QString& commandId)
    {
        if (!m_documents)
            return false;

        if (commandId == QLatin1String("doc.new_2d"))
        {
            const QString id = m_documents->createDocument(DocumentKind::TwoD);
            emit statusMessage(QStringLiteral("Created %1.").arg(m_documents->documentById(id)->displayTitle()));
            return true;
        }
        if (commandId == QLatin1String("doc.new_3d"))
        {
            const QString id = m_documents->createDocument(DocumentKind::ThreeD);
            emit statusMessage(QStringLiteral("Created %1.").arg(m_documents->documentById(id)->displayTitle()));
            return true;
        }
        if (commandId == QLatin1String("doc.close_active"))
        {
            DocumentSession* active = m_documents->activeDocument();
            if (!active)
                return true;
            // 所有关闭路径都经过桥接审批，不能在命令层绕过忙碌检查。
            if (m_closeRequestHandler)
                m_closeRequestHandler(active->id());
            else
                emit confirmCloseRequested(active->id());
            return true;
        }
        if (commandId == QLatin1String("view.switch_to_2d") || commandId == QLatin1String("view.switch_to_3d"))
        {
            DocumentSession* active = m_documents->activeDocument();
            if (!active)
            {
                emit statusMessage(QStringLiteral("No active document to switch."));
                return true;
            }
            const DocumentKind target = commandId == QLatin1String("view.switch_to_3d")
                ? DocumentKind::ThreeD : DocumentKind::TwoD;
            if (m_documents->setKind(active->id(), target))
                emit statusMessage(QStringLiteral("%1 switched to %2.")
                    .arg(active->displayTitle(), kindWorkbenchId(target)));
            return true;
        }
        return false;
    }

    void AprilXCommandSink::dispatch(const QString& commandId, const QVariantMap& params)
    {
        if (dispatchShell(commandId))
            return;
        if (dispatchDocument(commandId))
            return;
        if (dispatchLaser(commandId))
            return;

        // 工具高亮由引擎接受后的 activeToolChanged 回执更新；
        // 视口尚未创建等无回执路径由命令端口在派发成功后显式回写。

        // 引擎端口需要知道命令落在哪个文档/维度（多文档：2D 命令不能落到 3D 文档上）。
        QVariantMap cadParams = params;
        if (m_documents)
        {
            DocumentSession* active = m_documents->activeDocument();
            const QString requestedId = cadParams.value(QStringLiteral("documentId")).toString();
            DocumentSession* target = requestedId.isEmpty()
                ? active : m_documents->documentById(requestedId);
            if (target)
            {
                // 显式目标优先；kind 始终取文档模型，禁止调用方伪造维度。
                cadParams.insert(QStringLiteral("documentId"), target->id());
                cadParams.insert(QStringLiteral("kind"), target->kindText());
            }
        }
        if (m_cadPort && m_cadPort->dispatch(commandId, cadParams))
        {
            const QString canonicalTool = CadUi::commandIdForToolName(
                CadUi::toolNameForCommandId(commandId));
            const bool toolSelection = !canonicalTool.isEmpty()
                || (cadParams.value(QStringLiteral("kind")).toString() == QLatin1String("3D")
                    && commandId.startsWith(QLatin1String("edit.transform_")));
            if (toolSelection && m_documents)
            {
                DocumentSession* target = m_documents->documentById(
                    cadParams.value(QStringLiteral("documentId")).toString());
                if (target)
                {
                    target->setActiveTool(canonicalTool.isEmpty() ? commandId : canonicalTool);
                }
            }
            return;
        }
        if (isUnsupportedPersistenceCommand(commandId))
        {
            emit statusMessage(QStringLiteral("Persistence is not available in this build: %1").arg(commandId));
            return;
        }
        if (isCadCommand(commandId) || commandId.startsWith(QLatin1String("doc.")))
        {
            emit statusMessage(QStringLiteral("Command rejected for the target document: %1").arg(commandId));
            return;
        }
        emit statusMessage(QStringLiteral("Unknown command: %1").arg(commandId));
    }

    bool AprilXCommandSink::isRegistered(const QString& commandId) const
    {
        if (isShellCommand(commandId) || isLaserCommand(commandId) || isCadCommand(commandId))
            return true;
        return commandId == QLatin1String("doc.new_2d")
            || commandId == QLatin1String("doc.new_3d")
            || commandId == QLatin1String("doc.close_active")
            || commandId == QLatin1String("view.switch_to_2d")
            || commandId == QLatin1String("view.switch_to_3d");
    }
}  // namespace AprX
