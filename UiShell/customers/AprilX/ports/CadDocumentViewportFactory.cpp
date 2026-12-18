#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include "CadDocumentViewportFactory.h"

#include <QWidget>

#include "DefaultViewportFactory.h"
#include "UiCad/src/UI/Services/SelectionService.h"
#include "UiCad/src/UI/Services/ViewportActionHub.h"
#include "UiCad/Ports/ICadViewport.h"
#include "bridge/AprilXBridge.h"
#include "UiCad/Services.h"
#include "model/DocumentManager.h"
#include "model/DocumentSession.h"
#include "UiCad/commands/CadCommandExecution.h"

namespace AprX
{
    void CadDocumentViewportFactory::setDocumentManager(DocumentManager* manager)
    {
        m_documents = manager;
        m_sceneStore.setIdentitySource(manager);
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
        const auto it = m_viewports.find(documentId);
        return it == m_viewports.end() ? nullptr : it->second->adapter.get();
    }

    void CadDocumentViewportFactory::wireCallbacks(DocumentSession* session, CadPorts::ICadViewport* viewport)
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
            if (!m_documents)
                return;
            if (DocumentSession* doc = m_documents->documentById(documentId))
            {
                const QString commandId = CadPorts::commandIdForToolName(toolName);
                doc->setActiveTool(commandId.isEmpty() ? toolName : commandId);
            }
        });
    }

    DocumentSceneContext* CadDocumentViewportFactory::ensureContext(DocumentSession* session)
    {
#if BUILD_UI3D
        return session->threeD() ? m_sceneStore.ensure3D(session->id())
                                 : m_sceneStore.ensure2D(session->id());
#else
        Q_UNUSED(session);
        return nullptr;
#endif
    }

    QWidget* CadDocumentViewportFactory::createViewport(DocumentSession* session, QWidget* parent)
    {
        if (!session)
            return new QWidget(parent);
        if (!m_factory)
            return m_fallback.createViewport(session, parent);

        DocumentSceneContext* ctx = m_sceneStore.ensure2D(session->id());
#if BUILD_UI3D
        if (ctx && session->threeD())
            ctx = m_sceneStore.ensure3D(session->id());
#endif
        if (!ctx)
        {
            // closing/unknown id 不得重新创建场景，也不能把新视口挂到已删除文档上。
            return m_fallback.createViewport(session, parent);
        }

        auto entry = std::make_unique<ViewportEntry>();
        std::unique_ptr<CadPorts::ICadViewport> viewport;
#if BUILD_UI3D
        if (session->threeD())
        {
            entry->factory.setServices3D(ctx->services3D.get());
            viewport = entry->factory.create3D(parent);
        }
        else
#endif
        {
            entry->factory.setSceneDocument2D(ctx->document2D.get());
            entry->factory.setOperationBus(ctx->operationBus2D.get());
            entry->factory.setSelectionService(ctx->selectionService2D.get());
            entry->factory.setLayerManager(ctx->layerManager2D.get());
            entry->factory.setLayerManagerBridge(ctx->layerBridge2D.get());
            entry->factory.setViewportActionHub(m_factory->viewportActionHub());
            viewport = entry->factory.create2D(parent);
        }
        if (!viewport || !viewport->widget())
            return m_fallback.createViewport(session, parent);

        QWidget* widget = viewport->widget();
        widget->setObjectName(QStringLiteral("aprilx.viewport.%1").arg(session->id()));
        wireCallbacks(session, viewport.get());
        entry->adapter = std::move(viewport);
        m_sceneStore.setViewportAttached(session->id(), true);
        CadPorts::ICadViewport* attached = entry->adapter.get();
        m_viewports.emplace(session->id(), std::move(entry));
        if (!session->threeD())
        {
            const QString toolName = CadPorts::toolNameForCommandId(session->activeTool());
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

    void CadDocumentViewportFactory::activateDocument(const QString& documentId)
    {
        auto it = m_viewports.find(documentId);
        if (it == m_viewports.end() || !it->second->adapter)
            return;
        if (m_factory && m_factory->viewportActionHub())
            m_factory->viewportActionHub()->clearViewport();
        it->second->adapter->makeActive();
    }

    void CadDocumentViewportFactory::destroyViewport(const QString& documentId, QWidget* viewport)
    {
        const auto it = m_viewports.find(documentId);
        if (it != m_viewports.end())
        {
            // 先析构适配器（注销中枢/回调），再删控件，最后随 map 条目释放 3D 服务。
            it->second->adapter.reset();
            delete viewport;
            m_viewports.erase(it);
            m_sceneStore.markViewportDetached(documentId);
            return;
        }
        // 占位面没有适配器；场景域只能由文档关闭流程释放，重建视口不得删除。
        m_fallback.destroyViewport(documentId, viewport);
        m_sceneStore.markViewportDetached(documentId);
    }
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
