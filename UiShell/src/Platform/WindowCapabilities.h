#pragma once

#include "Model/Spec/WindowCapabilities.h"

namespace AA
{
    // 平台层产出窗口能力（纯数据）。#if 平台宏只出现在这里，model/assembly 层不写。
    // 不导出符号（UiShell 内部使用）。未来 macOS/Linux 支持自绘标题栏时，只改这里。
    WindowCapabilities createWindowCapabilities();
}  // namespace AA
