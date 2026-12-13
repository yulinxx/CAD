#pragma once

#include <QString>

class QWidget;

namespace AprX
{
    class DocumentSession;

    // 文档视口工厂（ISP：只负责“为某会话造/毁视口”）。
    // Phase 1 实现是 PlaceholderViewportFactory（QML 占位面）；
    // Phase 2 换成真实工厂（包装 RenderViewport2DAdapter/Viewport3DAdapter 时，
    // 仍按会话的 kind 创建，MultiDocCenterView 与桥接/QML 完全不用改——OCP）。
    class IDocumentViewportFactory
    {
    public:
        virtual ~IDocumentViewportFactory() = default;

        // 所有权归调用方（中心视图的堆叠容器）。parent 传入时以其为父控件。
        virtual QWidget* createViewport(DocumentSession* session, QWidget* parent) = 0;
        // 只销毁视口；documentId 在会话移除后仍可用于拆除适配器，禁止据此释放场景域。
        virtual void destroyViewport(const QString& documentId, QWidget* viewport) = 0;
    };
}  // namespace AprX
