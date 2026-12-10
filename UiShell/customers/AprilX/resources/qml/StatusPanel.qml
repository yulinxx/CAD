import QtQuick
import QtQuick.Layouts

// 底部状态栏（纯展示）：消息文本 + 光标坐标 + 当前文档/工具 + 激光状态，
// 全部读桥接属性，本文件不发任何命令。
Rectangle {
    id: root

    property var theme: Theme {}

    color: theme.panel

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        spacing: 12

        Text {
            text: aprilx.statusText
            color: theme.text
            font.pixelSize: 12
            elide: Text.ElideRight
            Layout.fillWidth: true
            Layout.maximumWidth: 520
        }

        Text {
            text: qsTr("X %1  Y %2  Z %3").arg(
                      aprilx.cursorValid ? aprilx.cursorX.toFixed(2) : "--",
                      aprilx.cursorValid ? aprilx.cursorY.toFixed(2) : "--",
                      aprilx.cursorValid ? aprilx.cursorZ.toFixed(2) : "--")
            color: theme.textDim
            font.pixelSize: 11
            font.family: "Consolas"
        }

        Text {
            text: aprilx.hasActiveDocument ? aprilx.activeTool : ""
            color: theme.textDim
            font.pixelSize: 11
        }

        Rectangle {
            implicitWidth: laserChip.implicitWidth + 14
            implicitHeight: 18
            radius: 9
            color: root.laserColor(aprilx.laser.state)

            Text {
                id: laserChip
                anchors.centerIn: parent
                text: "Laser: " + aprilx.laser.state
                color: "#ffffff"
                font.pixelSize: 10
                font.bold: true
            }
        }

        Text {
            text: aprilx.hasActiveDocument ? (aprilx.activeTitle + " (" + aprilx.activeKind + ")") : qsTr("No document")
            color: theme.text
            font.pixelSize: 11
            elide: Text.ElideMiddle
            Layout.maximumWidth: 260
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 1
        color: theme.border
    }

    function laserColor(state) {
        switch (state) {
        case "running": return theme.ok;
        case "paused": return theme.warn;
        case "error": return theme.danger;
        default: return theme.panelAlt;
        }
    }
}
