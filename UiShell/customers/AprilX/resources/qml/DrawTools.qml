import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "components"

// 左侧工具列：按当前文档维度切换工具组（2D 绘图 / 3D 变换与建模）。
// 工具命令经命令端口激活真实视口；勾选态来自文档会话的命令 ID。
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

        ScrollView {
            id: toolScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            ScrollBar.vertical.policy: ScrollBar.AsNeeded
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            Column {
                width: toolScroll.availableWidth
                spacing: 4

                ButtonGroup {
                    id: toolGroup
                    exclusive: true
                }

                Repeater {
                    model: aprilx.isThreeD ? root.model3d : root.model2d

                    AprXButton {
                        required property var modelData
                        width: parent.width
                        height: 34
                        text: modelData.short
                        checkable: true
                        ButtonGroup.group: toolGroup
                        checked: aprilx.activeTool === modelData.id
                        enabled: modelData.available !== false && aprilx.hasActiveDocument
                        onClicked: aprilx.setActiveTool(modelData.id)
                        ToolTip.visible: hovered && enabled
                        ToolTip.text: modelData.available === false
                            ? qsTr("Requires GeoModelCore") : modelData.title
                    }
                }
            }
        }

        AprXButton {
            Layout.fillWidth: true
            Layout.preferredHeight: 30
            text: qsTr("FIT")
            enabled: aprilx.hasActiveDocument && aprilx.isCadConnected
            commandId: aprilx.isThreeD ? "view.fit_all" : "view.zoom_fit"
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Fit all in view")
        }
        AprXButton {
            Layout.fillWidth: true
            Layout.preferredHeight: 30
            text: qsTr("DEL")
            enabled: aprilx.hasActiveDocument && aprilx.isCadConnected
            commandId: "edit.delete"
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Delete selected")
        }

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
        { id: "tool.point", short: "PT", title: qsTr("Point") },
        { id: "tool.line", short: "LINE", title: qsTr("Line") },
        { id: "tool.polyline", short: "POLY", title: qsTr("Polyline") },
        { id: "tool.smartline", short: "SMART", title: qsTr("Smart line") },
        { id: "tool.polygon", short: "POLG", title: qsTr("Polygon") },
        { id: "tool.rectangle", short: "RECT", title: qsTr("Rectangle") },
        { id: "tool.triangle", short: "TRI", title: qsTr("Triangle") },
        { id: "tool.circle", short: "CIRC", title: qsTr("Circle") },
        { id: "tool.arc", short: "ARC", title: qsTr("Arc") },
        { id: "tool.ellipse", short: "ELL", title: qsTr("Ellipse") },
        { id: "tool.bezier2", short: "BEZ2", title: qsTr("Quadratic Bezier") },
        { id: "tool.bezier", short: "BEZ", title: qsTr("Cubic Bezier") },
        { id: "tool.spline", short: "SPL", title: qsTr("Spline") },
        { id: "tool.nurbs", short: "NURBS", title: qsTr("NURBS") },
        { id: "tool.text", short: "TEXT", title: qsTr("Text") },
        { id: "tool.bitmap", short: "IMG", title: qsTr("Image") },
        { id: "tool.qrcode", short: "QR", title: qsTr("QR code") }
    ]

    readonly property var model3d: [
        { id: "tool.select", short: "SEL", title: qsTr("Select / exit transform") },
        { id: "model.make_box", short: "BOX", title: qsTr("Box"), available: aprilx.geometricModelingAvailable },
        { id: "model.make_sphere", short: "SPH", title: qsTr("Sphere"), available: aprilx.geometricModelingAvailable },
        { id: "model.make_cylinder", short: "CYL", title: qsTr("Cylinder"), available: aprilx.geometricModelingAvailable },
        { id: "model.boolean_fuse", short: "UNION", title: qsTr("Boolean fuse"), available: aprilx.geometricModelingAvailable },
        { id: "model.boolean_cut", short: "CUT", title: qsTr("Boolean cut"), available: aprilx.geometricModelingAvailable },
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
