import QtQuick
import QtQuick.Controls
import ".."

// 共享命令按钮：外观/禁用/触发三件事收敛在此一处（可复用）；
// commandId 非空时点击即经桥接发命令，调用方也可以接 onClicked 自定义。
Button {
    id: control

    property var theme: Theme {}
    property string commandId: ""
    property bool accent: false
    property bool danger: false

    text: ""
    font.pixelSize: 12
    padding: 6
    horizontalPadding: 10
    verticalPadding: 4

    background: Rectangle {
        radius: 5
        color: !control.enabled ? control.theme.panelAlt
               : control.danger ? (control.down ? "#a9322e" : control.theme.danger)
               : control.accent ? (control.down ? "#0d4f96" : control.theme.accent)
               : control.checked ? control.theme.accent
               : control.hovered ? control.theme.panelAlt
               : control.theme.panel
        border.width: 1
        border.color: !control.enabled ? control.theme.border
                      : (control.accent || control.checked) && !control.danger ? control.theme.accent
                      : control.theme.border
        Behavior on color { ColorAnimation { duration: 90 } }
    }

    contentItem: Text {
        text: control.text
        font: control.font
        color: !control.enabled ? control.theme.textDim
               : (control.accent || control.checked || control.danger) ? control.theme.accentText
               : control.theme.text
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    onClicked: {
        if (commandId.length > 0 && typeof aprilx !== "undefined" && aprilx !== null)
            aprilx.dispatchCommand(commandId);
    }
}
