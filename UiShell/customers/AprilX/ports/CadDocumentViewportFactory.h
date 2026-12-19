#pragma once

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include <QString>
#include <map>
#include <memory>

#include "IDocumentViewportFactory.h"
#include "PlaceholderViewportFactory.h"
#include "ports/DocumentSceneStore.h"
#include "UiCad/Ports/ICadViewport.h"

namespace CadUi { class Runtime; class Services; }

namespace AprX
{
    class AprilXBridge;
    class DocumentManager;

    // 视口工厂薄适配：委托 CadUi::IMultiDocumentHost 创建/销毁视口，
    // 仅保留 AprilX 桥接回调与占位降级。
    class CadDocumentViewportFactory final : public IDocumentViewportFactory
    {
    public:
        void attach(CadUi::Runtime& runtime);
        void setViewportFactory(void* /*legacy*/) {}
        void setDocumentManager(DocumentManager* manager);
        void setBridge(AprilXBridge* bridge);
        void setThemeId(const QString& themeId);

        bool available() const { return m_services != nullptr; }
        CadPorts::ICadViewport* viewportForDocument(const QString& documentId) const;
        void activateDocument(const QString& documentId);
        void setSceneStore(DocumentSceneStore* store) { m_storePtr = store ? store : &m_ownedStore; }
        DocumentSceneStore& sceneStore() { return *m_storePtr; }
        const DocumentSceneStore& sceneStore() const { return *m_storePtr; }

        QWidget* createViewport(DocumentSession* session, QWidget* parent) override;
        void destroyViewport(const QString& documentId, QWidget* viewport) override;

    private:
        CadUi::Services* m_services = nullptr;
        DocumentManager* m_documents = nullptr;
        AprilXBridge* m_bridge = nullptr;
        PlaceholderViewportFactory m_fallback;
        DocumentSceneStore m_ownedStore;
        DocumentSceneStore* m_storePtr = &m_ownedStore;
    };
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
