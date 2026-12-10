import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "components"

// 右侧属性面板（上）：只编辑桥接暴露的文档级属性（标题/维度），
// 实体属性待选择服务接入后经同一桥接扩展，本文件不直接读 DocumentSession。
Rectangle {
    id: root

    property var theme: Theme {}

    color: theme.panel

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 10

        AprXSection {
            title: qsTr("Document")
            Layout.fillWidth: true

            AprXField {
                label: qsTr("Title")
                value: aprilx.activeTitle
                placeholder: qsTr("Untitled")
                enabled: aprilx.hasActiveDocument
                Layout.fillWidth: true
                onEdited: function(newValue) { aprilx.renameActiveDocument(newValue); }
            }

            RowLayout {
                spacing: 8
                Layout.fillWidth: true

                Text {
                    text: qsTr("Kind")
                    color: root.theme.text
                    font.pixelSize: 12
                    Layout.preferredWidth: 86
                }

                AprXButton {
                    text: qsTr("2D")
                    checkable: true
                    checked: !aprilx.isThreeD
                    enabled: aprilx.hasActiveDocument
                    Layout.fillWidth: true
                    onClicked: aprilx.switchActiveKind("2D")
                }
                AprXButton {
                    text: qsTr("3D")
                    checkable: true
                    checked: aprilx.isThreeD
                    enabled: aprilx.hasActiveDocument
                    Layout.fillWidth: true
                    onClicked: aprilx.switchActiveKind("3D")
                }
            }

            Text {
                text: qsTr("File: ") + (aprilx.activeFilePath.length > 0 ? aprilx.activeFilePath : qsTr("(not saved)"))
                color: root.theme.textDim
                font.pixelSize: 11
                elide: Text.ElideMiddle
                visible: aprilx.hasActiveDocument
                Layout.fillWidth: true
            }

            Text {
                text: qsTr("Active tool: %1").arg(aprilx.activeTool)
                color: root.theme.textDim
                font.pixelSize: 11
                visible: aprilx.hasActiveDocument
            }

            Text {
                text: qsTr("No active document.")
                visible: !aprilx.hasActiveDocument
                color: root.theme.textDim
                font.pixelSize: 12
            }
        }

        AprXSection {
            title: qsTr("Selection")
            Layout.fillWidth: true

            Text {
                text: qsTr("Entity properties appear here once the\nproperty model is bound (Phase 2b).")
                color: root.theme.textDim
                font.pixelSize: 12
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
        }

        Item { Layout.fillHeight: true }
    }
}
