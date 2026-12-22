#include "PlaceholderViewportFactory.h"

#include <QLabel>
#include <QQmlContext>
#include <QQuickWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include "bridge/AprilXBridge.h"
#include "model/DocumentSession.h"
#include "qml/QmlTheme.h"

namespace AprX
{
    QWidget* PlaceholderViewportFactory::createViewport(DocumentSession* session, QWidget* parent)
    {
        if (!session)
            return new QWidget(parent);

        auto* view = new QQuickWidget(parent);
        view->setObjectName(QStringLiteral("aprilx.viewport.%1").arg(session->id()));
        view->setResizeMode(QQuickWidget::SizeRootObjectToView);
        view->setMinimumSize(320, 240);

        if (QQmlContext* ctx = view->rootContext())
        {
            ctx->setContextProperty(QStringLiteral("aprilx"), m_bridge);
            ctx->setContextProperty(QStringLiteral("msTheme"), AprX::effectiveThemeId(m_themeId));
            ctx->setContextProperty(QStringLiteral("docId"), session->id());
            ctx->setContextProperty(QStringLiteral("docTitle"), session->displayTitle());
            ctx->setContextProperty(QStringLiteral("docKind"), session->kindText());
        }
        view->setSource(QUrl(QStringLiteral("qrc:/AprilX/qml/ViewportPlaceholder.qml")));

        if (view->status() == QQuickWidget::Error)
        {
            // QML 兜底：给原生占位控件而不是空白黑屏，方便定位资源问题。
            auto* fallback = new QWidget(parent);
            fallback->setObjectName(view->objectName());
            auto* layout = new QVBoxLayout(fallback);
            auto* label = new QLabel(
                QStringLiteral("%1 (%2)\nRender viewport pending (Phase 2)")
                    .arg(session->displayTitle(), session->kindText()),
                fallback);
            label->setAlignment(Qt::AlignCenter);
            layout->addWidget(label);
            delete view;
            return fallback;
        }
        return view;
    }

    void PlaceholderViewportFactory::destroyViewport(const QString&, QWidget* viewport)
    {
        delete viewport;
    }
}  // namespace AprX
