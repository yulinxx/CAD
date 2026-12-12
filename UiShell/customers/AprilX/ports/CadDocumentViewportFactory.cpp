#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadDocumentViewportFactory.h"

#include <QWidget>

#include "DefaultViewportFactory.h"
#include "ICadViewport.h"
#include "bridge/AprilXBridge.h"
#include "model/DocumentManager.h"
#include "model/DocumentSession.h"
#include "UI/Services/SelectionService.h"

namespace AprX
{
    void CadDocumentViewportFactory::setBridge(AprilXBridge* bridge)
    {
        m_bridge = bridge;
        m_fallback.setBridge(bridge);
    }

    void CadDocumentViewportFactory::setThemeId(const QString& themeId)
    {
        m_fallback.setThemeId(themeId);
    }

    ICadViewport* CadDocumentViewportFactory::viewportForDocument(const QString& documentId) const
    {
        const auto it = m_viewports.find(documentId);
        return it == m_viewports.end() ? nullptr : it->second.get();
    }

    void CadDocumentViewportFactory::wireCallbacks(DocumentSession* session, ICadViewport* viewport)
    {
        const QString documentId = session->id();
        // 坐标回写只进桥接（状态栏 X/Y/Z）；仅当前活动文档的光标才更新，避免后台标签串扰。
        viewport->setPositionCallback([this, documentId](double x, double y) {
            if (m_bridge && m_bridge->activeDocumentId() == documentId)
                m_bridge->setCursorPosition(x, y, 0.0, true);
        });
        viewport->setPosition3DCallback([this, documentId](double x, double y, double z, bool valid) {
            if (m_bridge && m_bridge->activeDocumentId() == documentId)
                m_bridge->setCursorPosition(x, y, z, valid);
        });
        // Esc 等操作让视口退回 SelectTool：回写到会话，桥接/工具列随之同步。
        viewport->setActiveToolCallback([this, documentId](const QString& toolName) {
            if (m_documents)
            {
                if (DocumentSession* doc = m_documents->documentById(documentId))
                    doc->setActiveTool(toolName);
            }
        });
    }

    DocumentSceneContext& CadDocumentViewportFactory::ensureContext(DocumentSession* session)
    {
        return session->threeD() ? m_sceneStore.ensure3D(session->id())
                                 : m_sceneStore.ensure2D(session->id());
    }

    QWidget* CadDocumentViewportFactory::createViewport(DocumentSession* session, QWidget* parent)
    {
        if (!session)
            return new QWidget(parent);
        if (!m_factory)
            return m_fallback.createViewport(session, parent);

        std::unique_ptr<ICadViewport> viewport;
        if (session->threeD())
        {
            // 3D: keep shared root-backed factory for now (engine 3D services are
            // owned by composition root). Scene/document isolation for 3D is
            // tracked as follow-up; the session still gets its own viewport slot.
            auto& ctx = m_sceneStore.ensure3D(session->id());
            if (!ctx.viewportWired3D)
            {
                // Use shared 3D scene manager from root factory.
                ctx.viewportFactory.setSceneManager3D(m_factory->services3D().sceneManager());
                ctx.viewportWired3D = true;
            }
            viewport = m_factory->create3D(parent);
        }
        else
        {
            auto& ctx = m_sceneStore.ensure2D(session->id());
            if (!ctx.viewportWired2D)
            {
                ctx.viewportFactory.setSceneDocument2D(ctx.document2D.get());
                ctx.viewportFactory.setOperationBus(ctx.operationBus2D.get());
                ctx.viewportFactory.setSelectionService(ctx.selectionService2D.get());
                ctx.viewportFactory.setLayerManager(ctx.layerManager2D.get());
                ctx.viewportFactory.setLayerManagerBridge(ctx.layerBridge2D.get());
                // Reuse root viewport action hub for global view commands.
                // (Per-document command routing remains limited by shared command bus.)
                ctx.viewportWired2D = true;
            }
            viewport = ctx.viewportFactory.create2D(parent);
        }
        if (!viewport || !viewport->widget())
            return m_fallback.createViewport(session, parent);

        QWidget* widget = viewport->widget();
        widget->setObjectName(QStringLiteral("aprilx.viewport.%1").arg(session->id()));
        wireCallbacks(session, viewport.get());
        m_viewports.emplace(session->id(), std::move(viewport));
        return widget;
    }

    void CadDocumentViewportFactory::destroyViewport(DocumentSession* session, QWidget* viewport)
    {
        if (session)
        {
            const auto it = m_viewports.find(session->id());
            if (it != m_viewports.end())
            {
                // 先让适配器析构（注销中枢登记/断开回调），再删控件 exactly 一次。
                m_viewports.erase(it);
                delete viewport;
                // Session closed => drop per-session scene state.
                m_sceneStore.remove(session->id());
                return;
            }
            m_sceneStore.remove(session->id());
        }
        m_fallback.destroyViewport(session, viewport);
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
