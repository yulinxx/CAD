#pragma once

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include <QString>

#include <memory>
#include <unordered_map>

#include "DefaultViewportFactory.h"

namespace Eg
{
    class SceneManager;
    class SceneManager3D;
}

class SceneDocument2D;
class SceneEditService;
class OperationBus;
class ISelectionService;
class SelectionService;
class LayerManager;
class QtLayerManagerBridge;

namespace AprX
{
    struct DocumentSceneContext
    {
        DocumentSceneContext();
        ~DocumentSceneContext();
        DocumentSceneContext(const DocumentSceneContext&) = delete;
        DocumentSceneContext& operator=(const DocumentSceneContext&) = delete;

        std::unique_ptr<Eg::SceneManager> scene2D;
        std::unique_ptr<SceneEditService> sceneEdit2D;
        std::unique_ptr<SelectionService> selectionService2D;
        std::unique_ptr<LayerManager> layerManager2D;
        std::unique_ptr<QtLayerManagerBridge> layerBridge2D;
        std::unique_ptr<SceneDocument2D> document2D;
        std::unique_ptr<OperationBus> operationBus2D;
#if BUILD_UI3D
        std::unique_ptr<Eg::SceneManager3D> scene3D;
#endif
        DefaultViewportFactory viewportFactory;
        bool viewportWired2D = false;
        bool viewportWired3D = false;
    };

    // Per-document scene ownership (Phase 2b item 2).
    // Each session gets its own 2D scene objects; viewports/bindings resolve by session id.
    class DocumentSceneStore
    {
    public:
        DocumentSceneStore();
        ~DocumentSceneStore();
        DocumentSceneStore(const DocumentSceneStore&) = delete;
        DocumentSceneStore& operator=(const DocumentSceneStore&) = delete;

        DocumentSceneContext& ensure2D(const QString& sessionId);
#if BUILD_UI3D
        DocumentSceneContext& ensure3D(const QString& sessionId);
#endif
        DocumentSceneContext* find(const QString& sessionId);
        const DocumentSceneContext* find(const QString& sessionId) const;
        void remove(const QString& sessionId);
        void clear();

    private:
        std::unordered_map<QString, std::unique_ptr<DocumentSceneContext>> m_contexts;
    };
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
