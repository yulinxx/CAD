#pragma once

#include <QString>

#include "UiShell/Export.h"
#include "UiShell/Contract/StatusBarSpec.h"

class QWidget;

namespace AA
{
    // 状态栏工厂（与 ITitleBarFactory 对称）。
    // 传入 statusBarFactory 时，UiShell 用其产出 RegionType::StatusBar 的中央控件，
    // 替代/补充通用 IWidgetFactory 面板；返回的 QWidget 所有权归父控件。
    class IStatusBarFactory
    {
    public:
        virtual ~IStatusBarFactory() = default;

    public:
        virtual QWidget* createStatusBar(const StatusBarSpec& spec, QWidget* parent) = 0;
    };
}  // namespace AA
