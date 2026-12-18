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
// 这两个类型属于共享 CAD 端口层（UiCad/ports），不是 AprilX 私有类型。
// 直接包含而不是在 AprX 里前置声明，避免声明出同名的另一套不完整类型。
#include "UiCad/ports/DefaultViewportFactory.h"
#include "ports/DocumentSceneStore.h"
#include "UiCad/Ports/ICadViewport.h"

namespace AprX
{
    class AprilXBridge;
    class DocumentManager;

    struct ViewportEntry
    {
        CadPorts::DefaultViewportFactory factory;
        std::unique_ptr<CadPorts::ICadViewport> adapter;
    };

    // 真实视口工厂（Phase 2a）：按会话 kind 经 April 同款 CadPorts::DefaultViewportFactory
    // 创建 RenderViewport2D/Viewport3D 适配器，一个文档一个适配器实例。
    // 组合根未建成时回退到占位面（诚实降级，不造假视口）。
    // 所有权：适配器由本工厂持有（map），控件 parent 为中心堆叠区；
    // destroyViewport 先注销适配器再删控件，与适配器析构语义对齐（见 April 适配层注释）。
    class CadDocumentViewportFactory final : public IDocumentViewportFactory
    {
    public:
        void setViewportFactory(CadPorts::DefaultViewportFactory* factory) { m_factory = factory; }
        void setDocumentManager(DocumentManager* manager);
        void setBridge(AprilXBridge* bridge);
        void setThemeId(const QString& themeId);

        bool available() const { return m_factory != nullptr; }
        CadPorts::ICadViewport* viewportForDocument(const QString& documentId) const;
        void activateDocument(const QString& documentId);
        void setSceneStore(DocumentSceneStore* store) { m_storePtr = store ? store : &m_ownedStore; }
        DocumentSceneStore& sceneStore() { return *m_storePtr; }
        const DocumentSceneStore& sceneStore() const { return *m_storePtr; }

        QWidget* createViewport(DocumentSession* session, QWidget* parent) override;
        void destroyViewport(const QString& documentId, QWidget* viewport) override;

    private:
        void wireCallbacks(DocumentSession* session, CadPorts::ICadViewport* viewport);
        DocumentSceneContext* ensureContext(DocumentSession* session);

        CadPorts::DefaultViewportFactory* m_factory = nullptr;  // 根工厂仅提供共享视图动作中枢与降级能力
        DocumentManager* m_documents = nullptr;
        AprilXBridge* m_bridge = nullptr;
        PlaceholderViewportFactory m_fallback;
        DocumentSceneStore m_ownedStore;
        DocumentSceneStore* m_storePtr = &m_ownedStore;
        // 值是 move-only 的 unique_ptr：QHash 需拷贝语义、std::hash<QString> 未特化，故用 std::map。
        std::map<QString, std::unique_ptr<ViewportEntry>> m_viewports;
    };
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
