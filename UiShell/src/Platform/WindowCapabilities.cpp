#include "Platform/WindowCapabilities.h"

#include <QtGlobal>

namespace AA
{
    WindowCapabilities createWindowCapabilities()
    {
        WindowCapabilities caps;

        // 自绘标题栏目前仅 Windows 支持（FramelessWindowHint + IWindowFrame）。
        // macOS/Linux 强制系统原生标题栏；未来若要对齐 Windows，把此处置 true 即可，model 层不变。
#if defined(Q_OS_WIN)
        caps.bCustomTitleBarSupported = true;
#else
        caps.bCustomTitleBarSupported = false;
#endif

        // 系统原生标题栏：现代桌面平台均支持。
        caps.bNativeTitleBarSupported = true;

        // 系统原生菜单栏：Qt 各平台 QMenuBar::setNativeMenuBar 均支持
        // （macOS 屏幕顶部；Windows 上 Qt 通常仍画窗口内菜单，但能力位为 true）。
        caps.bNativeMenuBarSupported = true;

        // Qt 默认状态栏 QMainWindow::statusBar()：QT_CONFIG(statusbar) 下恒可用。
        caps.bNativeStatusBarSupported = true;

        return caps;
    }
}  // namespace AA
