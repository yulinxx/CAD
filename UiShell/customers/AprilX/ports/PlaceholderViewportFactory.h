#pragma once

#include <QString>

#include "IDocumentViewportFactory.h"

namespace AprX
{
    class AprilXBridge;

    // Phase 1 视口工厂：每个文档一张 QML 占位面（显示标题/维度/脏状态与切换按钮）。
    // 这是“以后用于渲染”的那个槽位：Phase 2 只需替换工厂实现，槽位接口不变。
    class PlaceholderViewportFactory final : public IDocumentViewportFactory
    {
    public:
        void setBridge(AprilXBridge* bridge) { m_bridge = bridge; }
        void setThemeId(const QString& themeId) { m_themeId = themeId; }

        QWidget* createViewport(DocumentSession* session, QWidget* parent) override;
        void destroyViewport(const QString& documentId, QWidget* viewport) override;

    private:
        AprilXBridge* m_bridge = nullptr;
        QString m_themeId = QStringLiteral("light");
    };
}  // namespace AprX
