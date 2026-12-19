#include "Services/CommandExecutor.h"

#include "../ports/DefaultViewportFactory.h"
#include "CadCommandExecution.h"
#include "Composition/ApplicationCompositionRoot.h"
#include "Engine2D/Core/EntityClipboard.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "UI2D/Operation/CommandCatalog.h"
#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Operation/OperationRouting.h"

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#include "Engine3D/Selection/SelectionManager3D.h"
#include "UI3D/Edit/UndoRedoManager3D.h"
#include "UI3D/Operation/CommandCatalog3D.h"
#include "UI3D/Operation/OperationBus3D.h"
#endif

#include <unordered_map>

namespace CadUi
{
CommandExecutor::CommandExecutor(ApplicationCompositionRoot& root)
    : m_root(root)
{
}

CadCommandResult CommandExecutor::execute2D(const QString& commandId, const QVariantMap& params)
{
    // 绘图工具命令：先交给注入的工具激活回调（客户只提供“怎么激活工具”）。
    // 这样客户不再自建 DrawToolSwitchRegistry 或接触 OperationBus。
    const QString toolName = CadPorts::toolNameForCommandId(commandId);
    if (!toolName.isEmpty() && m_activeTool)
    {
        CadCommandResult result;
        result.mapped = true;
        result.route = CadCommandRoute::BareOperation;
        result.handlerPresent = true;
        result.state = m_activeTool(toolName) ? CadCommandState::Succeeded : CadCommandState::Failed;
        return result;
    }

    // 保留兼容路径：裸 operation 即使缺 handler 也交给 bus 记录。
    return CadPorts::executeSingle2D(commandId, m_root.operationBus(), params,
        CadPorts::BareOperationPolicy::RunMissingThroughBus);
}

bool CommandExecutor::has2DHandler(const QString& commandId) const
{
    OperationBus* bus = m_root.operationBus();
    if (!bus)
        return false;
    const OperationId operation = CommandCatalog::operationForCommandId(commandId);
    if (operation != OperationId::None)
        return OperationRouting::hasHandler(bus, operation);
    const UI::MenuActionId menuId = CommandCatalog::menuIdForCommandId(commandId);
    if (menuId != static_cast<UI::MenuActionId>(0))
        return OperationRouting::hasHandler(bus, OperationRouting::operationForMenu(menuId));
    return false;
}

bool CommandExecutor::isKnownCommand(const QString& commandId) const
{
    if (CommandCatalog::operationForCommandId(commandId) != OperationId::None)
        return true;
    if (CommandCatalog::menuIdForCommandId(commandId) != static_cast<UI::MenuActionId>(0))
        return true;
    if (CommandCatalog::findByToolName(commandId))
        return true;
#if BUILD_UI3D
    if (CommandCatalog3D::operationForCommandId(commandId) != OperationId3D::None)
        return true;
#endif
    return false;
}

CommandUiSnapshotBase CommandExecutor::snapshot2D() const
{
    CommandUiSnapshotBase snapshot;
    if (auto* clipboard = m_root.clipboard())
        snapshot.hasClipboard = clipboard->hasContent();
    if (IUndoRedoManager* undoRedo = m_root.undoRedoManager())
    {
        snapshot.canUndo = undoRedo->canUndo();
        snapshot.canRedo = undoRedo->canRedo();
    }

    SceneEditService* edit = m_root.sceneEditService();
    Eg::SceneManager* scene = edit ? edit->sceneManager() : nullptr;
    LayerManager* layers = m_root.layerManager();
    if (!scene || !layers)
        return snapshot;

    std::unordered_map<int, bool> lockedLayerCache;
    scene->forEachSelected([&](Eg::AprEntity* entity) {
        if (!entity)
            return;
        snapshot.selectionCount++;
        snapshot.hasSelection = true;
        if (entity->group())
            snapshot.groupToggleOn = true;
        const int layerId = layers->getEntityLayer(entity);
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
        const bool entityLocked = entity->locked();
        snapshot.anyLockedLayer = snapshot.anyLockedLayer || layerLocked;
        snapshot.anyLockedEntity = snapshot.anyLockedEntity || entityLocked;
        if (!layerLocked && !entityLocked)
            snapshot.anyEditable = true;
        if (!entity->visible())
            snapshot.anyHidden = true;
    });
    snapshot.groupToggleEnabled = snapshot.hasSelection
        && !(snapshot.anyLockedLayer || snapshot.anyLockedEntity || snapshot.anyHidden);
    return snapshot;
}

#if BUILD_UI3D
namespace
{
    CadPorts::Viewport3DServices* services3DOf(CadPorts::DefaultViewportFactory* factory)
    {
        return factory ? &factory->services3D() : nullptr;
    }
}

CadCommandResult CommandExecutor::execute3D(const QString& commandId, const QVariantMap& params)
{
    auto* services = services3DOf(m_viewportFactory);
    OperationBus3D* bus = services ? services->operationBus() : nullptr;
    return CadPorts::executeSingle3D(commandId, bus, params);
}

bool CommandExecutor::has3DHandler(const QString& commandId) const
{
    auto* services = services3DOf(m_viewportFactory);
    OperationBus3D* bus = services ? services->operationBus() : nullptr;
    if (!bus)
        return false;
    const OperationId3D operation = CommandCatalog3D::operationForCommandId(commandId);
    if (operation == OperationId3D::None)
        return false;
    return bus->hasOperation(operation);
}

CommandUiSnapshot3D CommandExecutor::snapshot3D() const
{
    CommandUiSnapshot3D snapshot;
    auto* services = services3DOf(m_viewportFactory);
    if (auto* scene = services ? services->sceneManager() : nullptr)
    {
        auto& sel = scene->selectionManager();
        snapshot.selectionCount = static_cast<int>(sel.getSelectedEntities().size());
        snapshot.hasSelection = snapshot.selectionCount > 0;
        snapshot.anyEditable = snapshot.hasSelection;
    }
    if (auto* undo = services ? services->undoRedoManager() : nullptr)
    {
        snapshot.canUndo = undo->canUndo();
        snapshot.canRedo = undo->canRedo();
    }
    if (services)
    {
        // 显示开关跨视口保存在 Viewport3DServices；3D 命令的 checkable 动作
        // 必须读取与视口实际状态同一份来源，否则切换后 QAction 勾选态不翻转。
        const CadPorts::ViewDisplayState3D& display = services->displayState3D();
        snapshot.wireframe = display.wireframe;
        snapshot.grid = display.showGrid;
        snapshot.bbox = display.showBBox;
        snapshot.floor = display.showFloor;
        snapshot.toolpathXray = display.toolpathXray;
    }
    return snapshot;
}
#endif

void CommandExecutor::setActiveToolHandler(ActiveToolHandler handler)
{
    m_activeTool = std::move(handler);
}
} // namespace CadUi
