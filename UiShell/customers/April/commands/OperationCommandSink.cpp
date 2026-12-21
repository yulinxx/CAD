#include "OperationCommandSink.h"

#include <QVariantMap>

#include "UiCad/Services.h"
#include "UiCad/CommandIds.h"
#include "UiDialogs/AboutDialogs.h"
#include "UiShell/Assembly/IShellRuntime.h"

namespace
{
    bool isShellCommand(const QString& commandId)
    {
        return commandId.startsWith(QLatin1String("theme."))
            || commandId.startsWith(QLatin1String("language."))
            || commandId == QLatin1String("help.about")
            || commandId == QLatin1String("view.switch_to_2d")
            || commandId == QLatin1String("view.switch_to_3d");
    }

    QString themeIdOf(const QString& commandId)
    {
        const QString name = commandId.mid(QStringLiteral("theme.").size());
        if (name == QLatin1String("dark")) return QStringLiteral("dark");
        if (name == QLatin1String("blue")) return QStringLiteral("blue");
        if (name == QLatin1String("slate")) return QStringLiteral("slate");
        if (name == QLatin1String("highcontrast")) return QStringLiteral("high_contrast");
        if (name == QLatin1String("system")) return QStringLiteral("system");
        return QStringLiteral("light");
    }
}  // namespace

namespace Apr
{
    bool OperationCommandSink::isShellHandledCommand(const QString& commandId)
    {
        return isShellCommand(commandId) || CadUi::isImportCommand(commandId);
    }

    void OperationCommandSink::setThreeD(bool is3D)
    {
        m_threeD = is3D;
        if (m_shellRuntime)
            m_shellRuntime->setActiveWorkbenchId(is3D ? QStringLiteral("3D") : QStringLiteral("2D"));
    }

    void OperationCommandSink::dispatch(const QString& commandId, const QVariantMap& params)
    {
        AA::IShellRuntime* runtime = m_shellRuntime;

        if (commandId.startsWith(QLatin1String("theme.")))
        {
            if (runtime)
                runtime->switchTheme(themeIdOf(commandId));
            return;
        }
        if (commandId.startsWith(QLatin1String("language.")))
        {
            if (runtime)
                runtime->switchLanguage(commandId.mid(QStringLiteral("language.").size()));
            return;
        }
        if (commandId == QLatin1String("help.about"))
        {
            if (runtime)
                runtime->openDialog(QString::fromLatin1(AA::about::kAboutDlgId), nullptr);
            return;
        }
        if (commandId == QLatin1String("view.switch_to_2d") || commandId == QLatin1String("view.switch_to_3d"))
        {
            if (!m_workbenchSwitch)
            {
                qWarning().noquote() << "[OperationCommandSink] Workbench switch has no host:" << commandId;
                return;
            }
            setThreeD(commandId == QLatin1String("view.switch_to_3d"));
            m_workbenchSwitch(commandId);
            if (runtime)
                runtime->refreshCenterView();
            return;
        }

        if (!m_services)
        {
            qWarning().noquote() << "[OperationCommandSink] Cannot dispatch without Services:" << commandId;
            return;
        }

        // 导入命令：文件对话框 + 导入（含用户取消）。
        if (CadUi::isImportCommand(commandId))
        {
            m_services->files().dispatchImportCommand(commandId, nullptr);
            return;
        }

        CadUi::ICommandExecutor& executor = m_services->commandExecutor();
        CadUi::CadCommandResult result;
        if (m_threeD)
        {
#if BUILD_UI3D
            result = executor.execute3D(commandId, params);
            if (result.mapped && result.handlerPresent)
                return;
#endif
            qWarning().noquote() << "[OperationCommandSink] Command not available in 3D:" << commandId;
            return;
        }

        result = executor.execute2D(commandId, params);
        if (result.route == CadUi::CadCommandRoute::Menu
            || result.route == CadUi::CadCommandRoute::Dialog
            || result.state == CadUi::CadCommandState::Started
            || result.state == CadUi::CadCommandState::Succeeded)
            return;

#if BUILD_UI3D
        if (result.state == CadUi::CadCommandState::Unmapped || result.state == CadUi::CadCommandState::NoHandler)
        {
            const auto result3d = executor.execute3D(commandId, params);
            if (result3d.mapped && result3d.handlerPresent)
                return;
        }
#endif
        if (result.state == CadUi::CadCommandState::Unmapped)
            qWarning().noquote() << "[OperationCommandSink] Unknown command:" << commandId;
    }

    bool OperationCommandSink::isRegistered(const QString& commandId) const
    {
        if (isShellCommand(commandId))
            return true;
        if (CadUi::isImportCommand(commandId))
            return true;
        return m_services && m_services->commandExecutor().isKnownCommand(commandId);
    }
}  // namespace Apr
