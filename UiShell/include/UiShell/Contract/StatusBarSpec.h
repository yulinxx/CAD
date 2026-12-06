#pragma once

#include <QString>

namespace AA
{
    // 状态栏描述信息（与 TitleBarSpec 对称；纯数据，控件由工厂构造）。
    struct StatusBarSpec
    {
        bool bEnabled = true;     // 是否启用
        QString strTitle;         // 可选标题/提示
        int nHeight = 28;         // 最小高度像素
    };
}  // namespace AA
