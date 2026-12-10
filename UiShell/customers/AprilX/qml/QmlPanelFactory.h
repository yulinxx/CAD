#pragma once

#include "UiShell/Contract/WidgetFactory.h"

namespace AprX
{
    class AprilXBridge;

    // QML 面板工厂：把 ui.json 的 props.qml 转成 QmlPanelWidget。
    // 面板清单完全由 profile 驱动；工厂只认识“桥接 + qml 文件名”，不认识任何面板内容。
    class QmlPanelFactory final : public AA::IWidgetFactory
    {
    public:
        void setBridge(AprilXBridge* bridge) { m_bridge = bridge; }

        QWidget* create(const AA::PanelCreateRequest& info) override;
        AA::PropsValidation validateProps(const QJsonObject& props) const override;

    private:
        AprilXBridge* m_bridge = nullptr;
    };
}  // namespace AprX
