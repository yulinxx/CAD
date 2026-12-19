#include "CompositionRoot.h"

#include <QVariantMap>

#include "UiCad/Runtime.h"
#include "UiCad/Services.h"
#include "UiCad/ProductInfo.h"
#include "UiCad/Commands.h"
#include "UiCad/Ports/ICadViewport.h"

#include "UI2D/Operation/CommandCatalog.h"
#if BUILD_UI3D
#include "UI3D/Operation/CommandCatalog3D.h"
#endif

#include "commands/Commands.h"
#include "commands/OperationCommandSink.h"
#include "panels/AprilWorkbench.h"

#include "UiShell/Assembly/HostWindow.h"
#include "UiShell/Assembly/IShellRuntime.h"
#include "UiShell/Contract/Command.h"

#include <QMainWindow>

namespace Apr
{
    void attachCommandSink(Commands& commands, ICommandSink* sink)
    {
        commands.setSink(sink);
    }

    namespace
    {
        // 命令态解析器只对“已注册”命令细化启用/勾选态。
        // 2D/3D 快照都从 ICommandExecutor 取，客户不再接触 OperationBus/SceneManager。
        void installCommandStateResolver(CadUi::Services& services, AprilWorkbench& workbench, Commands& commands)
        {
            commands.setStateResolver([&services, &workbench](const QString& commandId, AA::CommandStatus& status) {
                if (!status.bEnabled)
                    return;

                const bool is3D = workbench.kind() == Apr::ViewportKind::ThreeD;

#if BUILD_UI3D
                if (is3D)
                {
                    const OperationId3D op3d = CommandCatalog3D::operationForCommandId(commandId);
                    if (op3d == OperationId3D::None)
                    {
                        const bool isImport = commandId.startsWith(QLatin1String("file.import_"));
                        const bool is2DCommand = CommandCatalog::operationForCommandId(commandId) != OperationId::None
                            || CommandCatalog::menuIdForCommandId(commandId) != static_cast<UI::MenuActionId>(0);
                        if (is2DCommand && !isImport)
                            status.bEnabled = false;
                        return;
                    }
                    if (!services.commandExecutor().has3DHandler(commandId)
                        && !OperationCommandSink::isShellHandledCommand(commandId))
                    {
                        status.bEnabled = false;
                        return;
                    }
                    const CommandUiSnapshot3D snapshot = services.commandExecutor().snapshot3D();
                    const CommandEntry3D* entry = CommandCatalog3D::findByOperation(op3d);
                    if (entry && entry->enableRule != Cmd::Always)
                        status.bEnabled = Cmd::satisfy(entry->enableRule, snapshot);
                    if (entry && entry->checkable)
                    {
                        switch (op3d)
                        {
                        case OperationId3D::View_Wireframe: status.bChecked = snapshot.wireframe; break;
                        case OperationId3D::View_Grid: status.bChecked = snapshot.grid; break;
                        case OperationId3D::View_BBox: status.bChecked = snapshot.bbox; break;
                        case OperationId3D::View_Floor: status.bChecked = snapshot.floor; break;
                        case OperationId3D::View_ToolpathXray: status.bChecked = snapshot.toolpathXray; break;
                        default: break;
                        }
                    }
                    return;
                }
#else
                if (is3D)
                    return;
#endif

                // 视图开关态由 IViewService 提供（客户不触碰 ViewportActionHub）。
                if (commandId == QLatin1String("view.grid_visible"))
                    status.bChecked = services.view().isToggleEnabled(QStringLiteral("grid_visible"));
                else if (commandId == QLatin1String("view.snap_enabled"))
                    status.bChecked = services.view().isToggleEnabled(QStringLiteral("snap_enabled"));
                else if (commandId == QLatin1String("view.ortho_mode"))
                    status.bChecked = services.view().isToggleEnabled(QStringLiteral("ortho_mode"));
                else if (commandId == QLatin1String("view.angle_snap"))
                    status.bChecked = services.view().isToggleEnabled(QStringLiteral("angle_snap"));

                const UI::MenuActionId menuId = CommandCatalog::menuIdForCommandId(commandId);
                const CommandEntry2D* entry = (menuId != static_cast<UI::MenuActionId>(0))
                    ? CommandCatalog::findByMenuId(menuId) : nullptr;
                if (!entry)
                {
                    const OperationId op = CommandCatalog::operationForCommandId(commandId);
                    if (op != OperationId::None)
                        entry = CommandCatalog::findByOperation(op);
                }
                if (!entry)
                    return;

                const CommandUiSnapshotBase snapshot = services.commandExecutor().snapshot2D();
                if (entry->enableRule != Cmd::Always)
                    status.bEnabled = Cmd::satisfy(entry->enableRule, snapshot);
                if (entry->menuId == UI::MenuActionId::Edit_Group && entry->checkable)
                    status.bChecked = snapshot.groupToggleOn;
            });
        }

        // 左侧工具栏工具命令：客户只提供“怎么激活工具”，不注册 OperationBus operation。
        void installActiveToolHandler(CadUi::Services& services, AprilWorkbench& workbench)
        {
            services.commandExecutor().setActiveToolHandler(
                [&workbench](const QString& toolName) {
                    if (CadPorts::ICadViewport* viewport = workbench.cadViewport())
                        return viewport->setActiveTool(toolName);
                    return false;
                });
        }
    }  // namespace

    bool wireCompositionRoot(CadUi::Services& services,
                             AprilWorkbench& workbench,
                             Commands& commands,
                             OperationCommandSink& sink)
    {
        // 视口工厂由 UiCad::Services 持有并已装配；客户直接取用。
        workbench.setViewportFactory(&services.view().viewportFactory());
        const bool viewportWired = services.view().isAvailable();

        sink.setServices(&services);
        sink.setWorkbenchSwitch([&workbench](const QString& commandId) {
            workbench.setViewportKind(commandId == QLatin1String("view.switch_to_3d")
                ? ViewportKind::ThreeD : ViewportKind::TwoD);
        });

        installActiveToolHandler(services, workbench);
        attachCommandSink(commands, &sink);
        installCommandStateResolver(services, workbench, commands);
        return viewportWired;
    }

    bool attachCompositionRoot(CadUi::Runtime& runtime,
                               AprilWorkbench& workbench,
                               Commands& commands,
                               CompositionRootWiring& wiring,
                               OperationCommandSink& sink)
    {
        CadUi::ProductInfo productInfo;
        productInfo.applicationName = QStringLiteral("April");
        productInfo.organizationName = QStringLiteral("April");
        productInfo.fileFilterName = QStringLiteral("April 2D File");
        productInfo.screenshotsSubdir = QStringLiteral("April/Screenshots");
        wiring.built = runtime.build(AA::hostMainWindow(), productInfo);

        wiring.services = &runtime.services();
        wiring.wired = wireCompositionRoot(*wiring.services, workbench, commands, sink);
        return wiring.built;
    }

    void showRuntimeContextMenu(AA::IShellRuntime* runtime, const char* menuId, const QPoint& globalPos)
    {
        if (runtime)
            runtime->showContextMenu(QString::fromUtf8(menuId), globalPos, nullptr);
    }
}  // namespace Apr
