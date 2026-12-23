#include "QmlPanelFactory.h"

#include <QWidget>

#include "QmlPanelWidget.h"
#include "bridge/AprilXBridge.h"

namespace AprX
{
    QWidget* QmlPanelFactory::create(const AA::PanelCreateRequest& info)
    {
        QString qmlFile = info.props.value(QStringLiteral("qml")).toString();
        // 无 props.qml 时按 panelId 约定回退，保证手工 profile 也能落位而不是空白。
        if (qmlFile.isEmpty())
            qmlFile = info.strPanelId + QStringLiteral(".qml");
        auto* panel = new QmlPanelWidget(info.context, info.strPanelId, qmlFile, m_bridge, info.parent);
        panel->setObjectName(QStringLiteral("panel:") + info.strPanelId);
        // QML anchors.fill 根的 implicit size 为 0，面板最小尺寸由 profile 声明（缺省给保守值）。
        const int minWidth = info.props.value(QStringLiteral("minWidth")).toInt(180);
        const int minHeight = info.props.value(QStringLiteral("minHeight")).toInt(80);
        panel->setMinimumPanelSize(minWidth, minHeight);
        return panel;
    }

    AA::PropsValidation QmlPanelFactory::validateProps(const QJsonObject& props) const
    {
        AA::PropsValidation result;
        // props.qml 可省略：create() 会按 panelId + ".qml" 回退（与 create() 保持一致）。
        Q_UNUSED(props);
        return result;
    }
}  // namespace AprX
