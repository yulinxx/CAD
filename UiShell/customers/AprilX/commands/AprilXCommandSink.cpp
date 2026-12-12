#include "AprilXCommandSink.h"

#include "UiShell/Assembly/IShellRuntime.h"
#include "UiShell/Contract/DialogRegistry.h"
#include "UiDialogs/AboutDialogs.h"

#include "laser/LaserJobController.h"
#include "model/DocumentManager.h"
#include "model/DocumentSession.h"
#include "ports/ICadCommandPort.h"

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

        if (commandId == QLatin1String("doc.new_2d") || commandId == QLatin1String("file.new"))
        {
            const QString id = m_documents->createDocument(DocumentKind::TwoD);
            emit statusMessage(QStringLiteral("Created %1.").arg(m_documents->documentById(id)->displayTitle()));
            return true;
        }
        if (commandId == QLatin1String("doc.new_3d") || commandId == QLatin1String("file.new_scene"))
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
            if (active->dirty())
            {
                emit confirmCloseRequested(active->id());
                emit statusMessage(QStringLiteral("Unsaved changes in %1 - confirm discard to close.")
                    .arg(active->displayTitle()));
            }
            else
            {
                m_documents->closeDocument(active->id());
                emit statusMessage(QStringLiteral("Closed document."));
            }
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

        // 工具选择先落到当前文档（文档级状态），再转发引擎；转发失败不回滚选择。
        if (commandId.startsWith(QLatin1String("tool.")) && m_documents)
        {
            if (DocumentSession* active = m_documents->activeDocument())
                active->setActiveTool(commandId);
        }

        // 引擎端口需要知道命令落在哪个文档/维度（多文档：2D 命令不能落到 3D 文档上）。
        QVariantMap cadParams = params;
        if (m_documents)
        {
            if (DocumentSession* active = m_documents->activeDocument())
            {
                cadParams.insert(QStringLiteral("documentId"), active->id());
                cadParams.insert(QStringLiteral("kind"), active->kindText());
            }
        }
        if (m_cadPort && m_cadPort->dispatch(commandId, cadParams))
            return;
        if (isCadCommand(commandId) || commandId.startsWith(QLatin1String("doc.")))
        {
            emit statusMessage(QStringLiteral(
                "CAD engine is not connected yet (command queued for Phase 2): %1").arg(commandId));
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
            || commandId == QLatin1String("view.switch_to_3d")
            || commandId == QLatin1String("file.new")
            || commandId == QLatin1String("file.new_scene");
    }
}  // namespace AprX
