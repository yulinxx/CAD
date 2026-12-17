#include "Services/CommandExecutor.h"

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
    // 保留 April 旧路径：裸 operation 即使缺 handler 也交给 bus 记录。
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
CadCommandResult CommandExecutor::execute3D(const QString& commandId, const QVariantMap& params)
{
    // TODO(P1 WP2): 3D operation bus 由每视口 Viewport3DServices 提供；此处先返回未映射结果。
    (void)commandId;
    (void)params;
    return {};
}

bool CommandExecutor::has3DHandler(const QString& commandId) const
{
    (void)commandId;
    return false;
}

CommandUiSnapshot3D CommandExecutor::snapshot3D() const
{
    CommandUiSnapshot3D snapshot;
    if (auto* scene = m_root.sceneManager3D())
    {
        auto& sel = scene->selectionManager();
        snapshot.selectionCount = static_cast<int>(sel.getSelectedEntities().size());
        snapshot.hasSelection = snapshot.selectionCount > 0;
        snapshot.anyEditable = snapshot.hasSelection;
    }
    // TODO(P1 WP2): 3D 撤销/重做来自每视口 Viewport3DServices，待视口工厂配置后补齐。
    return snapshot;
}
#endif

void CommandExecutor::setActiveToolHandler(ActiveToolHandler handler)
{
    m_activeTool = std::move(handler);
}
} // namespace CadUi
