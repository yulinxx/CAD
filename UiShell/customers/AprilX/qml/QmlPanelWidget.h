#pragma once

#include <QQuickWidget>
#include <QString>

#include "UiShell/Contract/HostContext.h"

namespace AprX
{
    class AprilXBridge;

    // QML 面板宿主：唯一允许认识具体 QML 文件的 C++ 类（其余面板逻辑都在 .qml）。
    // 只做三件事：建 QQuickWidget、注入窄上下文（aprilx/msTheme/msPanelId/msStatusText）、响应主题/语言/状态推送。
    // 面板种类由 ui.json 的 props.qml 决定，新增面板不改本类（OCP）。
    class QmlPanelWidget final : public QQuickWidget,
                                 public AA::IHostContextAware,
                                 public AA::IRetranslatable,
                                 public AA::IStatusBarView
    {
        Q_OBJECT
        Q_PROPERTY(QString msStatusText READ msStatusText NOTIFY sigStatusTextChanged)

    public:
        QmlPanelWidget(const AA::HostContext& context,
                       const QString& panelId,
                       const QString& qmlFile,
                       AprilXBridge* bridge,
                       QWidget* parent = nullptr);
        ~QmlPanelWidget() override;

        void setHostContext(const AA::HostContext& context) override;
        void retranslate() override;
        void showStatusMessage(const QString& text) override;

        QString msStatusText() const { return m_statusText; }

        // QML 根多为 anchors.fill，implicit size 为 0；布局启发靠此最小尺寸（由工厂按 props 传入）。
        void setMinimumPanelSize(int width, int height);

    signals:
        void sigStatusTextChanged();

    private:
        void applyContextProperties();

        AA::HostContext m_context;
        QString m_panelId;
        QString m_qmlFile;
        QString m_statusText;
        AprilXBridge* m_bridge = nullptr;
    };
}  // namespace AprX
