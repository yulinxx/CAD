#include "OperationCommandSink.h"
#include "../../_compat/CadPortsAliases.h"

#include <QVariantMap>

#include "UiCad/CadCommandExecution.h"
#include "UI2D/Operation/CommandCatalog.h"
#include "UI2D/Operation/OperationBus.h"
#include "UiDialogs/AboutDialogs.h"
#include "UiShell/Assembly/IShellRuntime.h"

#if BUILD_UI3D
#include "UI3D/Operation/CommandCatalog3D.h"
#include "UI3D/Operation/OperationBus3D.h"
#endif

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
        return QStringLiteral("light");  // light / default / unknown
    }

}  // namespace

namespace Apr
{
    bool OperationCommandSink::isShellHandledCommand(const QString& commandId)
    {
        return isShellCommand(commandId) || CadPorts::isImportCommand(commandId);
    }

    bool OperationCommandSink::tryDispatchImport(const QString& commandId, const QVariantMap& params)
    {
        if (!CadPorts::isImportCommand(commandId) || !m_importDispatcher)
            return false;
        return m_importDispatcher(commandId, params);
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
            // Single owner: the command sink changes customer state first, then asks
            // the shell (which owns the widget tree) to mount the new viewport once.
            m_workbenchSwitch(commandId);
            if (runtime)
                runtime->refreshCenterView();
            return;
        }

#if BUILD_UI3D
        if (m_threeD && m_bus3D)
        {
            const CadPorts::CadCommandResult result3d = CadPorts::executeSingle3D(commandId, m_bus3D, params);
            if (result3d.mapped && result3d.handlerPresent)
                return;
        }
#endif
        // 3D 工作台下没有 3D 对应的命令（对齐/镜像/复制等 2D 编辑）不能落到隐藏的 2D 场景上。
        if (m_threeD)
        {
            if (tryDispatchImport(commandId, params))
                return;
            qWarning().noquote() << "[OperationCommandSink] Command not available in 3D:" << commandId;
            return;
        }

        if (!m_bus)
        {
#if BUILD_UI3D
            if (m_bus3D)
            {
                const CadPorts::CadCommandResult result3d = CadPorts::executeSingle3D(commandId, m_bus3D, params);
                if (result3d.mapped && result3d.handlerPresent)
                    return;
            }
#endif
            if (tryDispatchImport(commandId, params))
                return;
            qWarning().noquote() << "[OperationCommandSink] Cannot dispatch command without OperationBus:" << commandId;
            return;
        }

        // 与旧 Workbench2D::dispatchCommand 同一条路径：先按 MenuActionId 路由，
        // 以便旋转/对齐等参数不被丢弃；无法定位菜单项时回退到 OperationId。
        CadPorts::CadCommandResult result2d = CadPorts::executeSingle2D(commandId, m_bus, params,
            CadPorts::BareOperationPolicy::RunMissingThroughBus);
        if (result2d.route == CadPorts::CadCommandRoute::Menu
            || result2d.route == CadPorts::CadCommandRoute::Dialog)
            return;
        if (result2d.state == CadPorts::CadCommandState::Unmapped)
        {
#if BUILD_UI3D
            if (m_bus3D)
            {
                const CadPorts::CadCommandResult result3d = CadPorts::executeSingle3D(commandId, m_bus3D, params);
                if (result3d.mapped && result3d.handlerPresent)
                    return;
            }
#endif
            if (tryDispatchImport(commandId, params))
                return;
            qWarning().noquote() << "[OperationCommandSink] Unknown command:" << commandId;
            return;
        }
    }

    bool OperationCommandSink::isRegistered(const QString& commandId) const
    {
        if (isShellCommand(commandId))
            return true;
        if (CommandCatalog::operationForCommandId(commandId) != OperationId::None)
            return true;
#if BUILD_UI3D
        if (CommandCatalog3D::operationForCommandId(commandId) != OperationId3D::None)
            return true;
#endif
        return false;
    }
}  // namespace Apr
