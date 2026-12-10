import QtQuick
import QtQuick.Layouts
import "components"

// 无文档时的中心空态：引导新建 2D/3D 文档（创建后中心叠放区自动切换到该文档视口槽）。
Rectangle {
    property var theme: Theme {}

    color: theme.viewportBg

    ColumnLayout {
        anchors.centerIn: parent
        spacing: 14

        Text {
            text: qsTr("AprilX Laser Workbench")
            color: theme.text
            font.pixelSize: 22
            font.bold: true
            Layout.alignment: Qt.AlignHCenter
        }

        Text {
            text: qsTr("No documents open. Create a 2D drafting document or a 3D model document to begin.")
            color: theme.textDim
            font.pixelSize: 12
            horizontalAlignment: Text.AlignHCenter
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: 420
            wrapMode: Text.WordWrap
        }

        RowLayout {
            spacing: 10
            Layout.alignment: Qt.AlignHCenter

            AprXButton {
                text: qsTr("New 2D Document")
                accent: true
                onClicked: aprilx.newDocument("2D")
            }
            AprXButton {
                text: qsTr("New 3D Document")
                accent: true
                onClicked: aprilx.newDocument("3D")
            }
        }
    }
}
