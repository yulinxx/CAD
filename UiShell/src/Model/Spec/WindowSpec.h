#pragma once

#include <optional>

namespace AA
{
    // 顶层窗口的最小尺寸与边框/菜单/状态栏模式。
    // 标题栏形态默认由平台能力决定（Windows 自绘、macOS/Linux 原生），
    // 但可用 profile 覆盖（nativeTitleBar）；菜单栏/状态栏形态见下。
    struct WindowSpec
    {
        int minWidth = 800;
        int minHeight = 600;

        // 标题栏是否原生（tri-state）：
        //   true  -> 系统原生标题栏；菜单栏强制原生（R2）；
        //   false -> 自绘标题栏（仅平台支持 + 有 TitleBar 区域时生效，否则降级原生）；
        //   nullopt -> 用平台默认（WindowCapabilities::bCustomTitleBarSupported）。
        // 硬约束：无 TitleBar 区域 / titleBar.enabled=false / 平台不支持自绘 -> 强制原生。
        std::optional<bool> nativeTitleBar;

        // 兼容保留：仍解析该字段，但在 R2/R3 真值下菜单栏原生性等价于 nativeTitleBar：
        //   原生标题栏 -> 原生菜单栏（强制）；自绘标题栏 -> 嵌入/窗口内，不是原生菜单。
        // 真正可独立配置的是 menuBarInTitleBar。（注意 macOS 原生菜单不画 QAction 图标。）
        std::optional<bool> nativeMenuBar;

        // 自绘标题栏时菜单栏是否嵌入标题栏（tri-state）：
        //   true  -> 嵌入（需标题栏实现 ITitleBarMenuHost；内置 TitleBar 已实现）；
        //   false -> 独立一行；
        //   nullopt -> 默认嵌入（自绘标题栏 + 非原生菜单时）。
        // 仅 TitleBarMode::Custom 且 MenuBarMode!=Native 时有效；原生标题栏恒不嵌入。
        std::optional<bool> menuBarInTitleBar;

        // 状态栏是否 Qt 默认（tri-state，与标题栏对称）：
        //   true  -> Qt QStatusBar（QMainWindow::statusBar()）；
        //   false -> 自定义 RegionType::StatusBar + 面板；
        //   nullopt -> 默认：有 StatusBar 区域 -> 自定义，否则 Qt 默认。
        std::optional<bool> nativeStatusBar;
    };
}  // namespace AA
