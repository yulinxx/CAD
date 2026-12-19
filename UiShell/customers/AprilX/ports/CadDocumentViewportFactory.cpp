#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadDocumentViewportFactory.h"

#include <QWidget>

#include "UiCad/MultiDocument.h"
#include "UiCad/Runtime.h"
#include "UiCad/Services.h"
#include "UiCad/MultiDocWiring.h"
#include "bridge/AprilXBridge.h"
#include "model/DocumentManager.h"
#include "model/DocumentSession.h"
#include "UiCad/CommandIds.h"

namespace AprX
{
    void CadDocumentViewportFactory::attach(CadUi::Runtime& runtime)
    {
        m_services = &runtime.services();
        if (void* store = CadUi::multiDocumentStoreOpaque(*m_services))
            m_storePtr = static_cast<DocumentSceneStore*>(store);
    }

    void CadDocumentViewportFactory::setDocumentManager(DocumentManager* manager)
    {
        m_documents = manager;
        sceneStore().setIdentitySource(manager);
    }

    void CadDocumentViewportFactory::setBridge(AprilXBridge* bridge)
    {
        m_bridge = bridge;
        m_fallback.setBridge(bridge);
    }

    void CadDocumentViewportFactory::setThemeId(const QString& themeId)
    {
        m_fallback.setThemeId(themeId);
    }

    CadPorts::ICadViewport* CadDocumentViewportFactory::viewportForDocument(const QString& documentId) const
    {
        return m_services ? m_services->multiDocument().viewportForDocument(documentId) : nullptr;
    }

    void CadDocumentViewportFactory::activateDocument(const QString& documentId)
    {
        // 与旧工厂语义对齐：切换标签时更新动作中枢的活动视口，而不是改文档激活态。
        if (m_services)
            m_services->multiDocument().activateViewport(documentId);
    }

    QWidget* CadDocumentViewportFactory::createViewport(DocumentSession* session, QWidget* parent)
    {
        if (!session)
            return new QWidget(parent);
        if (!m_services)
            return m_fallback.createViewport(session, parent);

        DocumentSceneContext* ctx = sceneStore().ensure2D(session->id());
#if BUILD_UI3D
        if (ctx && session->threeD())
            ctx = sceneStore().ensure3D(session->id());
#endif
        if (!ctx)
            return m_fallback.createViewport(session, parent);

        CadUi::DocumentViewportCallbacks callbacks;
        const QString documentId = session->id();
        callbacks.onCursor2D = [this, documentId](double x, double y) {
            if (m_bridge && m_bridge->activeDocumentId() == documentId)
                m_bridge->setCursorPosition(x, y, 0.0, true);
        };
        callbacks.onCursor3D = [this, documentId](double x, double y, double z, bool valid) {
            if (m_bridge && m_bridge->activeDocumentId() == documentId)
                m_bridge->setCursorPosition(x, y, z, valid);
        };
        callbacks.onActiveToolChanged = [this, documentId](const QString& toolName) {
            if (!m_documents)
                return;
            if (DocumentSession* doc = m_documents->documentById(documentId))
            {
                const QString commandId = CadUi::commandIdForToolName(toolName);
                doc->setActiveTool(commandId.isEmpty() ? toolName : commandId);
            }
        };

        QWidget* widget = m_services->multiDocument().createViewport(documentId, parent, callbacks);
        CadPorts::ICadViewport* attached = m_services->multiDocument().viewportForDocument(documentId);
        if (!widget || !attached)
        {
            delete widget;
            return m_fallback.createViewport(session, parent);
        }
        widget->setObjectName(QStringLiteral("aprilx.viewport.%1").arg(documentId));

        if (!session->threeD())
        {
            const QString toolName = CadUi::toolNameForCommandId(session->activeTool());
            if (!toolName.isEmpty())
                attached->setActiveTool(toolName);
        }
        if (m_documents && m_documents->activeDocumentId() == session->id()
            && !m_documents->isThreeD(session->id()))
        {
            activateDocument(session->id());
        }
        return widget;
    }

    void CadDocumentViewportFactory::destroyViewport(const QString& documentId, QWidget* viewport)
    {
        if (m_services)
        {
            m_services->multiDocument().destroyViewport(documentId, viewport);
            return;
        }
        m_fallback.destroyViewport(documentId, viewport);
        sceneStore().markViewportDetached(documentId);
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
