import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "components"

// 顶部命令条：新建文档 | 2D/3D 分段切换 | 编辑 | 激光。
// 全部动作走桥接 dispatchCommand（与菜单同一条命令路径），本文件不直接碰文档对象。
Rectangle {
    id: root

    property var theme: Theme {}

    color: theme.panel

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        spacing: 6

        AprXButton {
            text: qsTr("+ 2D")
            commandId: "doc.new_2d"
            ToolTip.visible: hovered
            ToolTip.text: qsTr("New 2D document")
        }
        AprXButton {
            text: qsTr("+ 3D")
            commandId: "doc.new_3d"
            ToolTip.visible: hovered
            ToolTip.text: qsTr("New 3D document")
        }
        AprXButton {
            text: qsTr("Open")
            commandId: "file.open"
            enabled: aprilx.isCadConnected
            ToolTip.visible: hovered
            ToolTip.text: enabled ? qsTr("Open file") : qsTr("File service pending (Phase 2)")
        }
        AprXButton {
            text: qsTr("Save")
            commandId: "file.save"
            enabled: aprilx.isCadConnected
            ToolTip.visible: hovered
            ToolTip.text: enabled ? qsTr("Save document") : qsTr("File service pending (Phase 2)")
        }

        Rectangle {
            implicitWidth: 1
            implicitHeight: 22
            color: root.theme.border
            Layout.leftMargin: 4
            Layout.rightMargin: 4
        }

        // 2D/3D 分段开关：作用于当前文档（非全局视口），与标签页、视图菜单三处入口共用同一命令。
        Row {
            spacing: 0

            AprXButton {
                text: qsTr("2D")
                checkable: true
                checked: !aprilx.isThreeD
                enabled: aprilx.hasActiveDocument
                onClicked: aprilx.switchActiveKind("2D")
            }
            AprXButton {
                text: qsTr("3D")
                checkable: true
                checked: aprilx.isThreeD
                enabled: aprilx.hasActiveDocument
                onClicked: aprilx.switchActiveKind("3D")
            }
        }

        Rectangle {
            implicitWidth: 1
            implicitHeight: 22
            color: root.theme.border
            Layout.leftMargin: 4
            Layout.rightMargin: 4
        }

        AprXButton {
            text: qsTr("Undo")
            commandId: "edit.undo"
            enabled: aprilx.isCadConnected
        }
        AprXButton {
            text: qsTr("Redo")
            commandId: "edit.redo"
            enabled: aprilx.isCadConnected
        }

        Item { Layout.fillWidth: true }

        Text {
            text: aprilx.hasActiveDocument
                  ? aprilx.activeTitle + "  ·  " + aprilx.activeKind
                  : qsTr("No document")
            color: root.theme.textDim
            font.pixelSize: 12
            elide: Text.ElideRight
            Layout.maximumWidth: 280
        }

        AprXButton {
            text: qsTr("Preview")
            commandId: "laser.preview"
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Preview toolpath")
        }
        AprXButton {
            text: qsTr("Start")
            accent: true
            commandId: "laser.start_process"
            enabled: aprilx.laser.canStart
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Start laser process")
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: theme.border
    }
}
