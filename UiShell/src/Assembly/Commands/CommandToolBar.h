#pragma once

#include "UiShell/Contract/WidgetFactory.h"
#include "UiShell/Export.h"

namespace AA
{
    // shell 自带的通用工具栏面板
    inline constexpr const char* kToolBarFactoryId = "msui.toolbar";

    // 测试直接构造该工厂；UiShell 共享构建时需要类级导出。
    class UI_SHELL_API CommandToolBarFactory final : public IWidgetFactory
    {
    public:
        QWidget* create(const PanelCreateRequest& info) override;
        PropsValidation validateProps(const QJsonObject& props) const override;
    };
}  // namespace AA
