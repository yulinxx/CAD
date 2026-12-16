#include "CompositionRoot.h"

#include "panels/AprilWorkbench.h"
#include "ports/CompositionRootAdapter.h"
#include "commands/Commands.h"
#include "commands/OperationCommandSink.h"
#include "CadCommandExecution.h"
#include "ports/DrawToolSwitchRegistry.h"

// ---- AprilCore ----
#include "Composition/ApplicationCompositionRoot.h"
#include "Import/ImportOptions.h"
#include "Import/ImportResult.h"
#include "Import/ImportService.h"
#include "Log/AprLogger.h"
#include "Engine2D/Core/EntityClipboard.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Engine/Edit/IUndoRedoManager.h"
#include "UI/Command/CommandActionHubBase.h"
#include "UI/Command/CommandUiSnapshotBase.h"
#include "UI/Services/ViewportActionHub.h"
#include "UI2D/Operation/CommandCatalog.h"

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#include "Engine3D/Selection/SelectionManager3D.h"
#include "UI3D/Edit/UndoRedoManager3D.h"
#include "UI3D/Operation/CommandActionHub3D.h"
#include "UI3D/Operation/CommandCatalog3D.h"
#include "UI3D/Operation/OperationBus3D.h"
#include "UI3D/Render3D/IViewport3DFacade.h"
#endif

// ---- UiShell ----
#include "UiShell/Assembly/HostWindow.h"
#include "UiShell/Assembly/IShellRuntime.h"

#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include <QGuiApplication>
#include <unordered_map>

namespace Apr
{
    void attachCommandSink(Commands& commands, ICommandSink* sink)
    {
        commands.setSink(sink);
    }

    namespace
    {
        CommandUiSnapshotBase capture2DSnapshot(ApplicationCompositionRoot& root)
        {
            CommandUiSnapshotBase snapshot;

            if (auto* clipboard = root.clipboard())
                snapshot.hasClipboard = clipboard->hasContent();
            else if (auto* clipboard = QGuiApplication::clipboard())
                snapshot.hasClipboard = !clipboard->text().isEmpty();

            if (IUndoRedoManager* undoRedo = root.undoRedoManager())
            {
                snapshot.canUndo = undoRedo->canUndo();
                snapshot.canRedo = undoRedo->canRedo();
            }

            SceneEditService* edit = root.sceneEditService();
            Eg::SceneManager* scene = edit ? edit->sceneManager() : nullptr;
            LayerManager* layers = root.layerManager();
            if (!scene || !layers)
                return snapshot;

            std::unordered_map<int, bool> lockedLayerCache;
            scene->forEachSelected([&](Eg::AprEntity* e) {
                if (!e)
                    return;
                snapshot.selectionCount++;
                snapshot.hasSelection = true;

                if (e->group())
                    snapshot.groupToggleOn = true;   // 选中已成组图元 → 群组按钮 checked

                const int layerId = layers->getEntityLayer(e);
                bool layerLocked = false;
                auto it = lockedLayerCache.find(layerId);
                if (it == lockedLayerCache.end())
                {
                    layerLocked = layers->isLayerLocked(layerId);
                    lockedLayerCache.emplace(layerId, layerLocked);
                }
                else
                {
                    layerLocked = it->second;
                }

                const bool entityLocked = e->locked();
                snapshot.anyLockedLayer = snapshot.anyLockedLayer || layerLocked;
                snapshot.anyLockedEntity = snapshot.anyLockedEntity || entityLocked;
                if (!layerLocked && !entityLocked)
                    snapshot.anyEditable = true;
                if (!e->visible())
                    snapshot.anyHidden = true;
            });
                        // 群组可用：有选中且未锁定/未隐藏。
            snapshot.groupToggleEnabled = snapshot.hasSelection
                && !(snapshot.anyLockedLayer || snapshot.anyLockedEntity || snapshot.anyHidden);
return snapshot;
        }

        void installCommandStateResolver(ApplicationCompositionRoot& root, AprilWorkbench& workbench, CompositionRootAdapter& adapter, Commands& commands)
        {
            commands.setStateResolver([&root, &workbench, &adapter](const QString& commandId, AA::CommandStatus& status) {
                // 只细化“已注册”命令的启用态；未注册仍保持禁用。
                if (!status.bEnabled)
                    return;

                const bool is3D = (workbench.kind() == Apr::ViewportKind::ThreeD);

#if BUILD_UI3D
                if (is3D)
                {
                    const OperationId3D op3d = CommandCatalog3D::operationForCommandId(commandId);
                    if (op3d == OperationId3D::None)
                    {
                        // 只有 2D 编辑命令在 3D 下置灰（分派层同样拦截）；导入/外壳命令保持可用。
                        const bool isImport = commandId.startsWith(QLatin1String("file.import_"));
                        const bool is2DCommand = CommandCatalog::operationForCommandId(commandId) != OperationId::None
                            || CommandCatalog::menuIdForCommandId(commandId) != static_cast<UI::MenuActionId>(0);
                        if (is2DCommand && !isImport)
                            status.bEnabled = false;
                        return;
                    }
                    const CommandEntry3D* entry = CommandCatalog3D::findByOperation(op3d);
                    if (!entry)
                        return;

                    auto* dvf = dynamic_cast<Apr::DefaultViewportFactory*>(adapter.viewportFactory());
                    auto* bus3d = dvf ? dvf->services3D().operationBus() : nullptr;
                    // 3D 目录里有 id 不代表 bus 上真的注册了 handler。Shell 自处理命令
                    // 的判定与分派口共用一份实现；bus 还没建立时也置灰，避免点出
                    // “Command not available in 3D”。
                    if (!OperationCommandSink::isShellHandledCommand(commandId)
                        && (!bus3d || !bus3d->hasOperation(op3d)))
                    {
                        status.bEnabled = false;
                        return;
                    }

                    CommandUiSnapshot3D snapshot;
                    if (dvf)
                    {
                        const auto& s3d = dvf->services3D();
                        if (auto* scene3d = s3d.sceneManager())
                        {
                            auto& sel = scene3d->selectionManager();
                            snapshot.selectionCount = static_cast<int>(sel.getSelectedEntities().size());
                            snapshot.hasSelection = snapshot.selectionCount > 0;
                            snapshot.anyEditable = snapshot.hasSelection;
                        }
                        if (auto* undo = s3d.undoRedoManager())
                        {
                            snapshot.canUndo = undo->canUndo();
                            snapshot.canRedo = undo->canRedo();
                        }

                        if (bus3d)
                        {
                            if (auto* display = dynamic_cast<UI3D::IViewportDisplay3D*>(bus3d->context().renderWidget))
                            {
                                snapshot.wireframe = display->isWireframeMode();
                                snapshot.grid = display->isShowGrid();
                                snapshot.bbox = display->isShowBBox();
                                snapshot.floor = display->isShowFloor();
                            }
                        }
                    }

                    if (entry->enableRule != Cmd::Always)
                        status.bEnabled = Cmd::satisfy(entry->enableRule, snapshot);

                    if (entry->checkable)
                    {
                        switch (op3d)
                        {
                        case OperationId3D::View_Wireframe: status.bChecked = snapshot.wireframe; break;
                        case OperationId3D::View_Grid: status.bChecked = snapshot.grid; break;
                        case OperationId3D::View_BBox: status.bChecked = snapshot.bbox; break;
                        case OperationId3D::View_Floor: status.bChecked = snapshot.floor; break;
                        default:
                            break;
                        }
                    }
                    return;
                }
#else
                if (is3D)
                    return;
#endif

                // 这四个开关只有命令 ID 映射，没有旧 MenuAction 元数据条目；
                // 启用态已由 sink 判定，勾选态直接读取活动视口。
                if (auto* hub = root.viewportActionHub())
                {
                    if (commandId == QLatin1String("view.grid_visible"))
                        status.bChecked = hub->isEnabled(QStringLiteral("grid_visible"));
                    else if (commandId == QLatin1String("view.snap_enabled"))
                        status.bChecked = hub->isEnabled(QStringLiteral("snap_enabled"));
                    else if (commandId == QLatin1String("view.ortho_mode"))
                        status.bChecked = hub->isEnabled(QStringLiteral("ortho_mode"));
                    else if (commandId == QLatin1String("view.angle_snap"))
                        status.bChecked = hub->isEnabled(QStringLiteral("angle_snap"));
                }

                // 2D 命令规则
                const UI::MenuActionId menuId = CommandCatalog::menuIdForCommandId(commandId);
                const CommandEntry2D* entry = (menuId != static_cast<UI::MenuActionId>(0))
                    ? CommandCatalog::findByMenuId(menuId)
                    : nullptr;
                if (!entry)
                {
                    const OperationId op = CommandCatalog::operationForCommandId(commandId);
                    if (op != OperationId::None)
                        entry = CommandCatalog::findByOperation(op);
                }
                if (!entry)
                    return;

                const CommandUiSnapshotBase snapshot = capture2DSnapshot(root);
                if (entry->enableRule != Cmd::Always)
                    status.bEnabled = Cmd::satisfy(entry->enableRule, snapshot);

                // 群组切换：bChecked = 选中项包含群组（统一快照 groupToggleOn）→ 工具栏/菜单显示“取消群组”。
                if (entry->menuId == UI::MenuActionId::Edit_Group && entry->checkable)
                    status.bChecked = snapshot.groupToggleOn;

                // 其余 2D checkable 命令：保留既有动作状态，不在此猜测 toggle 语义。
            });
        }
    }  // namespace

    bool wireCompositionRoot(ApplicationCompositionRoot& root,
                             AprilWorkbench& workbench,
                             Commands& commands,
                             CompositionRootAdapter& adapter,
                             OperationCommandSink& sink,
                             DrawToolSwitchRegistry& toolSwitchRegistry)
    {
        if (!root.isBuilt())
            return false;

        // adapter 由调用方（customer 的模块部件）持有，函数返回后不能留下悬空指针。
        // 低耦合转发：AprilCore -> Apr::DefaultViewportFactory -> Apr::RenderViewport2DAdapter -> RenderViewport2D；不暴露 raw 给 UiShell。
        if (auto* dvf = dynamic_cast<Apr::DefaultViewportFactory*>(adapter.viewportFactory()))
        {
            dvf->setSceneDocument2D(root.document2D());
            dvf->setOperationBus(root.operationBus());
            dvf->setSelectionService(root.selectionService());
            dvf->setLayerManager(root.layerManager());
            dvf->setLayerManagerBridge(root.layerManagerBridge());
            // 视图命令（zoom_in/out/fit/reset/pan）的唯一落点是组合根的动作中枢；
            // 不注入时视口工厂拿不到活动视口，菜单点击静默无效。
            dvf->setViewportActionHub(root.viewportActionHub());
            // 3D 文档/相机绑定组合根持有的 SceneManager3D；切到 3D 时才有场景可渲染。
            dvf->setSceneManager3D(root.sceneManager3D());
#if BUILD_UI3D
            sink.setBus3D(dvf->services3D().operationBus());
#endif
        }
        workbench.setViewportFactory(adapter.viewportFactory()); // Apr::IViewportFactory -> Apr::DefaultViewportFactory
        const bool viewportWired = adapter.hasSceneDocument2D() || adapter.hasOperationBus();

        // M6：命令不再经 WorkbenchWindow/UiWorkbench。客户侧 OperationCommandSink
        // 直接把 2D 命令交给 OperationBus，把 theme/language/help 交回 UiShell。
        sink.setBus(root.operationBus());
        ImportService* importService = root.importService();
        sink.setImportDispatcher([importService](const QString& commandId, const QVariantMap&) {
            if (!importService)
                return false;
            const CadPorts::ImportCommandSpec* spec = CadPorts::findImportCommandSpec(commandId);
            if (!spec)
                return false;
            const QString path = QFileDialog::getOpenFileName(QApplication::activeWindow(),
                QString::fromUtf8(spec->title), QString(), QString::fromUtf8(spec->filter));
            if (path.isEmpty())
                return true; // 用户取消也算已处理
            ImportOptions options;
            options.importAsNewDocument = false;
            options.autoFit = true;
            const ImportResult result = importService->importFile(path, options);
            if (!result.success)
                APR_WARNF("[OperationCommandSink] Import failed: %s", result.message.toUtf8().constData());
            return true;
        });
        sink.setWorkbenchSwitch([&workbench](const QString& commandId) {
            // Customer only records the desired kind. OperationCommandSink owns the
            // command-level handoff and asks the shell to remount the center widget.
            workbench.setViewportKind(commandId == QLatin1String("view.switch_to_3d")
                ? ViewportKind::ThreeD
                : ViewportKind::TwoD);
        });

        // 左侧工具栏按钮走 CommandCatalog → OperationBus → 视口；注册留在客户层。
        toolSwitchRegistry.setBus(root.operationBus());
        toolSwitchRegistry.setWorkbench(&workbench);
        toolSwitchRegistry.registerAll();
        attachCommandSink(commands, &sink);
        installCommandStateResolver(root, workbench, adapter, commands);

        return viewportWired;
    }

    bool attachCompositionRoot(AprilWorkbench& workbench,
                               Commands& commands,
                               CompositionRootWiring& wiring,
                               OperationCommandSink& sink,
                               DrawToolSwitchRegistry& toolSwitchRegistry,
                               ApplicationCompositionRoot* existing)
    {
        ApplicationCompositionRoot* root = existing;
        if (!root)
            root = ApplicationCompositionRoot::instance();
        if (!root)
        {
            wiring.ownedRoot = std::make_unique<ApplicationCompositionRoot>();
            root = wiring.ownedRoot.get();
        }

        // M6：主窗口由 UiShell 在 createCustomerModule() 之前发布；组合根只借用指针。
        root->setMainWindow(AA::hostMainWindow());

        // 尝试装配（幂等；已 build 直接返回 true）
        if (!root->isBuilt())
            root->build();

        wiring.root = root;
        root->setWorkbenchIdProvider([&workbench]() {
            return workbench.kind() == ViewportKind::ThreeD ? QStringLiteral("3D") : QStringLiteral("2D");
        });
        wiring.built = root->isBuilt();
        if (!wiring.built)
            return false;

        // adapter 与它内部的 DefaultViewportFactory 必须和 workbench 同寿命：
        // 它们由 customer 的 ModuleParts 持有（wiring 成员），不是本函数栈对象。
        if (!wiring.adapter)
            wiring.adapter = std::make_unique<CompositionRootAdapter>(*root);

        wiring.wired = wireCompositionRoot(
            *root, workbench, commands, *wiring.adapter, sink, toolSwitchRegistry);
        return wiring.wired;
    }

    void showRuntimeContextMenu(AA::IShellRuntime* runtime, const char* menuId, const QPoint& globalPos)
    {
        if (runtime)
            runtime->showContextMenu(QString::fromUtf8(menuId), globalPos, nullptr);
    }
}  // namespace Apr
