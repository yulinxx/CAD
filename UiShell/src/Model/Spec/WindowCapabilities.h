#pragma once

#include "Model/Spec/WindowSpec.h"

namespace AA
{
    // Platform window capabilities (pure data, produced by the platform layer and injected
    // into the model layer; the model layer never reads platform macros itself).
    //   Windows        : custom title bar + native menu bar supported.
    //   macOS / Linux  : native title bar only (custom title bar not supported yet).
    // To make macOS/Linux match Windows later, only flip createWindowCapabilities(); model layer unchanged.
    struct WindowCapabilities
    {
        // Platform supports "no system frame + custom-drawn title bar". Windows=true; macOS/Linux=false.
        bool bCustomTitleBarSupported = false;
        // Platform supports a system-native title bar. true on modern desktop platforms.
        bool bNativeTitleBarSupported = true;
        // Platform supports a system-native menu bar (macOS screen-top / QMenuBar::setNativeMenuBar(true)).
        bool bNativeMenuBarSupported = true;
        // Platform supports Qt default status bar (QMainWindow::statusBar()).
        bool bNativeStatusBarSupported = true;
    };

    // Title bar mode (after combining platform caps + profile override + hard constraints).
    enum class TitleBarMode
    {
        Native,  // system-native title bar: no custom widget, no frameless, no event filter
        Custom   // UiShell custom-drawn title bar
    };

    // Menu bar mode (after applying R2/R3 constraints).
    enum class MenuBarMode
    {
        Native,            // system-native menu bar: QMenuBar::setNativeMenuBar(true), not embedded
        InWindow,          // separate in-window row (Qt-drawn QMenuBar), not embedded
        EmbeddedInTitleBar // embedded in custom title bar; only when TitleBarMode::Custom and not native menu
    };

    // Status bar mode (symmetric with title bar).
    enum class StatusBarMode
    {
        Native,  // Qt default QStatusBar: QMainWindow::statusBar()
        Custom   // UiShell custom RegionType::StatusBar + panels
    };

    // Resolved window-chrome decision (pure data).
    struct WindowChrome
    {
        TitleBarMode titleBar = TitleBarMode::Native;
        MenuBarMode menuBar = MenuBarMode::Native;
        StatusBarMode statusBar = StatusBarMode::Custom;
    };

    // Fold profile overrides + platform capabilities + hard constraints into one resolution
    // (model-layer pure function; no Qt platform macros).
    //
    //   titleBar native = !hasTitleBarRegion                       hard: no TitleBar region
    //                  || !caps.bCustomTitleBarSupported           hard: platform has no custom title bar
    //                  || window.nativeTitleBar.value_or(!caps.bCustomTitleBarSupported)
    //                                                              profile override / platform default
    //
    //   R2 menu       native = titleBar==Native                    native title bar => native menu bar
    //                                                              (window.nativeMenuBar kept for compat,
    //                                                               equivalent here; platform fallback InWindow)
    //   R3 embed      embed  = titleBar==Custom && hasMenuBarRegion && !nativeMenu
    //                  && window.menuBarInTitleBar.value_or(true)
    //
    //   statusBar     native = !hasStatusBarRegion                hard: no StatusBar region
    //                  || !caps.bNativeStatusBarSupported          platform has no Qt default status bar
    //                  || window.nativeStatusBar.value_or(false)   profile override (default custom)
    inline WindowChrome resolveWindowChrome(const WindowSpec& window,
                                            const WindowCapabilities& caps,
                                            bool hasTitleBarRegion,
                                            bool hasStatusBarRegion,
                                            bool hasMenuBarRegion)
    {
        WindowChrome chrome;

        // ---- title bar ----
        const bool wantNativeTitleBar =
            window.nativeTitleBar.value_or(!caps.bCustomTitleBarSupported);
        const bool titleBarNative =
            !hasTitleBarRegion                // hard: no TitleBar region
            || !caps.bCustomTitleBarSupported // hard: platform has no custom title bar
            || wantNativeTitleBar;            // profile override / platform default
        chrome.titleBar = titleBarNative ? TitleBarMode::Native : TitleBarMode::Custom;

        // ---- menu bar ----
        // R2: native title bar => native menu bar; R3: custom title bar => embed/in-window, not native menu.
        if (chrome.titleBar == TitleBarMode::Native)
        {
            chrome.menuBar = caps.bNativeMenuBarSupported
                ? MenuBarMode::Native
                : MenuBarMode::InWindow;               // platform has no native menu -> in-window
        }
        else if (hasMenuBarRegion
                 && window.menuBarInTitleBar.value_or(true))
        {
            chrome.menuBar = MenuBarMode::EmbeddedInTitleBar;  // R3: custom title bar + embed allowed
        }
        else
        {
            chrome.menuBar = MenuBarMode::InWindow;
        }

        // ---- status bar (symmetric with title bar) ----
        const bool statusBarNative =
            !hasStatusBarRegion                        // hard: no StatusBar region
            || !caps.bNativeStatusBarSupported         // platform has no Qt default status bar
            || window.nativeStatusBar.value_or(false); // profile override (default custom)
        chrome.statusBar = statusBarNative ? StatusBarMode::Native : StatusBarMode::Custom;

        return chrome;
    }
}  // namespace AA
