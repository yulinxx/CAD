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

namespace AprX
{
    class AprilXBridge;
    class DefaultViewportFactory;
    class DocumentManager;
    class ICadViewport;

    // 真实视口工厂（Phase 2a）：按会话 kind 经 April 同款 DefaultViewportFactory
    // 创建 RenderViewport2D/Viewport3D 适配器，一个文档一个适配器实例。
    // 组合根未建成时回退到占位面（诚实降级，不造假视口）。
    // 所有权：适配器由本工厂持有（map），控件 parent 为中心堆叠区；
    // destroyViewport 先注销适配器再删控件，与适配器析构语义对齐（见 April 适配层注释）。
    class CadDocumentViewportFactory final : public IDocumentViewportFactory
    {
    public:
        void setViewportFactory(DefaultViewportFactory* factory) { m_factory = factory; }
        void setDocumentManager(DocumentManager* manager) { m_documents = manager; }
        void setBridge(AprilXBridge* bridge);
        void setThemeId(const QString& themeId);

        bool available() const { return m_factory != nullptr; }
        ICadViewport* viewportForDocument(const QString& documentId) const;

        QWidget* createViewport(DocumentSession* session, QWidget* parent) override;
        void destroyViewport(DocumentSession* session, QWidget* viewport) override;

    private:
        void wireCallbacks(DocumentSession* session, ICadViewport* viewport);

        DefaultViewportFactory* m_factory = nullptr;
        DocumentManager* m_documents = nullptr;
        AprilXBridge* m_bridge = nullptr;
        PlaceholderViewportFactory m_fallback;
        // 值是 move-only 的 unique_ptr：QHash 需拷贝语义、std::hash<QString> 未特化，故用 std::map。
        std::map<QString, std::unique_ptr<ICadViewport>> m_viewports;
    };
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
