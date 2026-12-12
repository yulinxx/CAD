#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "DocumentSceneStore.h"

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "UI/Services/SelectionService.h"
#include "UI/Documents/SceneDocument2D.h"
#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Edit/QtLayerManagerBridge.h"

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#endif

namespace AprX
{
    DocumentSceneContext::DocumentSceneContext() = default;
    DocumentSceneContext::~DocumentSceneContext() = default;
    DocumentSceneStore::DocumentSceneStore() = default;
    DocumentSceneStore::~DocumentSceneStore() = default;

    DocumentSceneContext& DocumentSceneStore::ensure2D(const QString& sessionId)
    {
        auto& slot = m_contexts[sessionId];
        if (!slot)
            slot = std::make_unique<DocumentSceneContext>();
        if (!slot->scene2D)
        {
            slot->scene2D = std::make_unique<Eg::SceneManager>();
            slot->layerManager2D = std::make_unique<LayerManager>(slot->scene2D.get());
            slot->sceneEdit2D = std::make_unique<SceneEditService>(slot->scene2D.get(), nullptr);
            slot->sceneEdit2D->setLayerManager(slot->layerManager2D.get());
            slot->selectionService2D = std::make_unique<SelectionService>(slot->scene2D.get());
            slot->document2D = std::make_unique<SceneDocument2D>(slot->sceneEdit2D.get());
            slot->operationBus2D = std::make_unique<OperationBus>();
        }
        return *slot;
    }

#if BUILD_UI3D
    DocumentSceneContext& DocumentSceneStore::ensure3D(const QString& sessionId)
    {
        auto& slot = m_contexts[sessionId];
        if (!slot)
            slot = std::make_unique<DocumentSceneContext>();
        if (!slot->scene3D)
            slot->scene3D = std::make_unique<Eg::SceneManager3D>();
        return *slot;
    }
#endif

    DocumentSceneContext* DocumentSceneStore::find(const QString& sessionId)
    {
        auto it = m_contexts.find(sessionId);
        return it == m_contexts.end() ? nullptr : it->second.get();
    }

    const DocumentSceneContext* DocumentSceneStore::find(const QString& sessionId) const
    {
        auto it = m_contexts.find(sessionId);
        return it == m_contexts.end() ? nullptr : it->second.get();
    }

    void DocumentSceneStore::remove(const QString& sessionId)
    {
        m_contexts.erase(sessionId);
    }

    void DocumentSceneStore::clear()
    {
        m_contexts.clear();
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
