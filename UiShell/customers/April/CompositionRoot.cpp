#include "CompositionRoot.h"

#include "panels/AprilWorkbench.h"
#include "ports/CompositionRootAdapter.h"
#include "commands/Commands.h"
#include "commands/OperationCommandSink.h"
#include "ports/DrawToolSwitchRegistry.h"

// ---- AprilCore ----
#include "Composition/ApplicationCompositionRoot.h"
#include "Engine2D/Core/EntityClipboard.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Engine/Edit/IUndoRedoManager.h"
#include "UI/Command/CommandActionHubBase.h"
#include "UI/Command/CommandUiSnapshotBase.h"
#include "UI2D/Operation/CommandCatalog.h"

// ---- UiShell ----
#include "UiShell/Assembly/HostWindow.h"
#include "UiShell/Assembly/IShellRuntime.h"

#include <QGuiApplication>
#include <QClipboard>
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
            return snapshot;
        }

        void installCommandStateResolver(ApplicationCompositionRoot& root, AprilWorkbench& workbench, Commands& commands)
        {
            commands.setStateResolver([&root, &workbench](const QString& commandId, AA::CommandStatus& status) {
                // 只细化“已注册”命令的启用态；未注册仍保持禁用。
                if (!status.bEnabled)
                    return;
                // 3D 工作台下 2D 快照规则不适用；3D 状态由后续 3D resolver 接管。
                if (workbench.kind() == Apr::ViewportKind::ThreeD)
                    return;

                // 查 2D 命令规则。找不到则保留默认 enabled。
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
                if (entry->enableRule == Cmd::Always)
                    return;

                const CommandUiSnapshotBase snapshot = capture2DSnapshot(root);
                status.bEnabled = Cmd::satisfy(entry->enableRule, snapshot);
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
        const bool viewportWired = adapter.hasSceneDocument2D() || adapter.hasOperationBus() || adapter.hasUiServices();

        // M6：命令不再经 WorkbenchWindow/UiWorkbench。客户侧 OperationCommandSink
        // 直接把 2D 命令交给 OperationBus，把 theme/language/help 交回 UiShell。
        sink.setBus(root.operationBus());
        sink.setImportService(root.importService());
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
        installCommandStateResolver(root, workbench, commands);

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
