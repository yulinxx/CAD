import QtQuick
import QtQuick.Layouts
import "components"

// 每文档视口槽的 Phase 1 占位面：后续渲染视口（RenderViewport2D/Viewport3D 适配层）
// 将整体替换本文件所在位置，槽位契约（docId/docTitle/docKind/docDirty + aprilx 桥接）保持不变。
// doc* 属性由 PlaceholderViewportFactory 在创建时注入，文档变化时由中心视图经 rootObject 更新。
Item {
    id: root

    property string docId: ""
    property string docTitle: ""
    property string docKind: "2D"
    property bool docDirty: false
    property var theme: Theme {}

    Canvas {
        id: viewportCanvas
        anchors.fill: parent
        onPaint: {
            var ctx = getContext("2d");
            ctx.fillStyle = root.theme.viewportBg;
            ctx.fillRect(0, 0, width, height);
            ctx.strokeStyle = root.theme.grid;
            ctx.lineWidth = 1;
            var step = 40;
            ctx.beginPath();
            for (var x = step; x < width; x += step) {
                ctx.moveTo(x, 0);
                ctx.lineTo(x, height);
            }
            for (var y = step; y < height; y += step) {
                ctx.moveTo(0, y);
                ctx.lineTo(width, y);
            }
            ctx.stroke();
            ctx.strokeStyle = root.theme.accent;
            ctx.beginPath();
            ctx.moveTo(20, height - 20);
            ctx.lineTo(20, height - 70);
            ctx.moveTo(20, height - 20);
            ctx.lineTo(70, height - 20);
            ctx.stroke();
        }
        Component.onCompleted: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
    }

    // Canvas 的 onPaint 不是属性绑定：Theme.qml 的 dark 变化不会自动重绘。
    Connections {
        target: root.theme
        function onDarkChanged() {
            viewportCanvas.requestPaint();
        }
    }

    ColumnLayout {
        anchors.centerIn: parent
        spacing: 10

        Text {
            text: root.docKind
            color: root.theme.accent
            font.pixelSize: 72
            font.bold: true
            horizontalAlignment: Text.AlignHCenter
            Layout.alignment: Qt.AlignHCenter
        }

        Text {
            text: root.docTitle + (root.docDirty ? "  ●" : "")
            color: root.theme.text
            font.pixelSize: 16
            font.bold: true
            horizontalAlignment: Text.AlignHCenter
            Layout.alignment: Qt.AlignHCenter
        }

        Text {
            text: qsTr("Render viewport pending (Phase 2)")
            color: root.theme.textDim
            font.pixelSize: 12
            horizontalAlignment: Text.AlignHCenter
            Layout.alignment: Qt.AlignHCenter
        }

        RowLayout {
            spacing: 8
            Layout.alignment: Qt.AlignHCenter

            AprXButton {
                text: qsTr("Switch to 2D")
                visible: root.docKind === "3D"
                onClicked: {
                    aprilx.activateDocument(root.docId);
                    aprilx.switchActiveKind("2D");
                }
            }
            AprXButton {
                text: qsTr("Switch to 3D")
                visible: root.docKind === "2D"
                onClicked: {
                    aprilx.activateDocument(root.docId);
                    aprilx.switchActiveKind("3D");
                }
            }
        }
    }
}
