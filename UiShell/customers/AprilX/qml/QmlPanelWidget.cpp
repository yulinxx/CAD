#include "QmlPanelWidget.h"

#include <QDebug>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QUrl>

#include "bridge/AprilXBridge.h"
#include "QmlTheme.h"

namespace AprX
{
    QmlPanelWidget::QmlPanelWidget(const AA::HostContext& context,
                                   const QString& panelId,
                                   const QString& qmlFile,
                                   AprilXBridge* bridge,
                                   QWidget* parent)
        : QQuickWidget(parent)
        , m_context(context)
        , m_panelId(panelId)
        , m_qmlFile(qmlFile)
        , m_bridge(bridge)
    {
        setResizeMode(QQuickWidget::SizeRootObjectToView);
        setMinimumWidth(120);
        applyContextProperties();
        setSource(QUrl(QStringLiteral("qrc:/AprilX/qml/%1").arg(m_qmlFile)));
        if (status() == QQuickWidget::Error)
        {
            for (const QQmlError& error : errors())
                qWarning().noquote() << "AprilX: QML panel failed to load:" << error.toString();
        }
    }

    QmlPanelWidget::~QmlPanelWidget()
    {
        setSource(QUrl());
    }

    void QmlPanelWidget::setMinimumPanelSize(int width, int height)
    {
        if (width > 0 || height > 0)
            setMinimumSize(qMax(width, 0), qMax(height, 0));
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void QmlPanelWidget::setHostContext(const AA::HostContext& context)
    {
        m_context = context;
        applyContextProperties();
    }

    void QmlPanelWidget::retranslate()
    {
        applyContextProperties();
        if (engine())
            engine()->retranslate();
    }

    void QmlPanelWidget::showStatusMessage(const QString& text)
    {
        if (m_statusText == text)
            return;
        m_statusText = text;
        emit sigStatusTextChanged();
        if (QQmlContext* ctx = rootContext())
            ctx->setContextProperty(QStringLiteral("msStatusText"), text);
    }

    void QmlPanelWidget::applyContextProperties()
    {
        QQmlContext* ctx = rootContext();
        if (!ctx)
            return;
        ctx->setContextProperty(QStringLiteral("aprilx"), m_bridge);
        ctx->setContextProperty(QStringLiteral("msTheme"), effectiveThemeId(m_context.strThemeId));
        ctx->setContextProperty(QStringLiteral("msLanguage"), m_context.strLanguageId);
        ctx->setContextProperty(QStringLiteral("msPanelId"), m_panelId);
        ctx->setContextProperty(QStringLiteral("msStatusText"), m_statusText);
    }
}  // namespace AprX
