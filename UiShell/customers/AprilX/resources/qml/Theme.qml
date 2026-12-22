import QtQuick

// 共享主题（OCP：换肤只改这一文件双色板，全部面板经 msTheme 上下文切换深/浅）。
// msTheme 由 QmlPanelWidget 在加载前注入（AA::HostContext.strThemeId，
// 调色板为深色时已经 QmlTheme.h 折算为 "dark"，与 C++ 画布同一规则）。
QtObject {
    readonly property bool dark: msTheme === "dark" || msTheme === "high_contrast"

    readonly property color bg: dark ? "#23272e" : "#f4f5f7"
    readonly property color panel: dark ? "#2b3038" : "#ffffff"
    readonly property color panelAlt: dark ? "#333945" : "#e9ebef"
    readonly property color border: dark ? "#454c59" : "#cfd4dc"
    readonly property color text: dark ? "#e8eaed" : "#1f242c"
    readonly property color textDim: dark ? "#9aa3b0" : "#68707c"
    readonly property color accent: dark ? "#4da3ff" : "#1668c4"
    readonly property color accentText: "#ffffff"
    readonly property color danger: "#d64541"
    readonly property color warn: "#d9930d"
    readonly property color ok: "#2e9e5b"
    readonly property color viewportBg: dark ? "#17191d" : "#dfe3e8"
    readonly property color grid: dark ? "#262b33" : "#c6ccd4"
}
