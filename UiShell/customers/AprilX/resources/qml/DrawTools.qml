import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "components"

// 左侧工具列：按当前文档维度切换工具组（2D 绘图 / 3D 建模）。
// 勾选态绑定桥接的 activeTool（文档级状态）；点击经 dispatchCommand 进入命令链，
// 引擎回执与否不影响工具选择本身。图标名用短标签，避免缺字形字体的问题。
Rectangle {
    id: root

    property var theme: Theme {}

    color: theme.panel

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 6
        spacing: 4

        Text {
            text: aprilx.isThreeD ? qsTr("3D tools") : qsTr("Draw")
            color: theme.textDim
            font.pixelSize: 10
            font.bold: true
            Layout.alignment: Qt.AlignHCenter
        }

        Repeater {
            model: aprilx.isThreeD ? root.model3d : root.model2d

            AprXButton {
                required property var modelData
                text: modelData.short
                checkable: true
                checked: aprilx.activeTool === modelData.id
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                onClicked: aprilx.setActiveTool(modelData.id)
                ToolTip.visible: hovered
                ToolTip.text: modelData.title
            }
        }

        Item { Layout.fillHeight: true }

        Text {
            text: aprilx.isCadConnected ? "" : qsTr("Engine\npending")
            color: theme.warn
            font.pixelSize: 9
            horizontalAlignment: Text.AlignHCenter
            Layout.alignment: Qt.AlignHCenter
        }
    }

    readonly property var model2d: [
        { id: "tool.select", short: "SEL", title: qsTr("Select") },
        { id: "tool.line", short: "LINE", title: qsTr("Line") },
        { id: "tool.polyline", short: "POLY", title: qsTr("Polyline") },
        { id: "tool.polygon", short: "POLG", title: qsTr("Polygon") },
        { id: "tool.circle", short: "CIRC", title: qsTr("Circle") },
        { id: "tool.arc", short: "ARC", title: qsTr("Arc") },
        { id: "tool.rectangle", short: "RECT", title: qsTr("Rectangle") },
        { id: "tool.bezier", short: "BEZ", title: qsTr("Cubic Bezier") },
        { id: "tool.text", short: "TEXT", title: qsTr("Text") }
    ]

    readonly property var model3d: [
        { id: "tool.select", short: "SEL", title: qsTr("Select") },
        { id: "model.make_box", short: "BOX", title: qsTr("Box") },
        { id: "model.make_sphere", short: "SPH", title: qsTr("Sphere") },
        { id: "model.make_cylinder", short: "CYL", title: qsTr("Cylinder") },
        { id: "model.boolean_fuse", short: "UNION", title: qsTr("Boolean fuse") },
        { id: "model.boolean_cut", short: "CUT", title: qsTr("Boolean cut") },
        { id: "edit.transform_translate", short: "MOVE", title: qsTr("Move") },
        { id: "edit.transform_rotate", short: "ROT", title: qsTr("Rotate") },
        { id: "edit.transform_scale", short: "SCL", title: qsTr("Scale") }
    ]

    Rectangle {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 1
        color: theme.border
    }
}
