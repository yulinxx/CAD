import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "components"

// 左侧场景面板：上半部分是文档列表（多文档的第二入口，与标签页共用同一模型），
// 下半部分是场景层级——引擎未接入前显式空态，不展示假数据。
Rectangle {
    id: root

    property var theme: Theme {}

    color: theme.panel

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 10

        AprXSection {
            title: qsTr("Documents")
            Layout.fillWidth: true

            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                AprXButton {
                    text: qsTr("+ 2D")
                    commandId: "doc.new_2d"
                    Layout.fillWidth: true
                }
                AprXButton {
                    text: qsTr("+ 3D")
                    commandId: "doc.new_3d"
                    Layout.fillWidth: true
                }
            }

            ListView {
                id: docList
                Layout.fillWidth: true
                Layout.preferredHeight: 168
                clip: true
                model: aprilx.documents
                spacing: 2

                delegate: Rectangle {
                    required property var model
                    width: ListView.view.width
                    height: 30
                    radius: 5
                    color: model.active ? root.theme.panelAlt : "transparent"
                    border.width: model.active ? 1 : 0
                    border.color: root.theme.accent

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 4
                        spacing: 6

                        Rectangle {
                            implicitWidth: 26
                            implicitHeight: 16
                            radius: 3
                            color: model.isThreeD ? root.theme.accent : root.theme.panelAlt
                            Text {
                                anchors.centerIn: parent
                                text: model.kind
                                color: model.isThreeD ? root.theme.accentText : root.theme.text
                                font.pixelSize: 10
                                font.bold: true
                            }
                        }

                        Text {
                            text: model.title
                            color: root.theme.text
                            font.pixelSize: 12
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        Text {
                            text: "●"
                            visible: model.dirty
                            color: root.theme.warn
                            font.pixelSize: 10
                        }

                        Button {
                            flat: true
                            text: "×"
                            font.pixelSize: 15
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24
                            onClicked: aprilx.closeDocument(model.docId)
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Close document")

                            background: Rectangle {
                                radius: 4
                                color: parent.hovered ? root.theme.panelAlt : "transparent"
                            }
                            contentItem: Text {
                                text: "×"
                                color: root.theme.textDim
                                font.pixelSize: 15
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        z: -1
                        onClicked: aprilx.activateDocument(model.docId)
                    }
                }
            }

            Text {
                text: qsTr("No documents open.")
                visible: aprilx.activeDocumentIndex < 0
                color: root.theme.textDim
                font.pixelSize: 12
            }
        }

        AprXSection {
            title: qsTr("Scene")
            Layout.fillWidth: true

            Text {
                text: qsTr("Scene tree model binding pending (Phase 2b).\nDocuments above are fully functional.")
                color: root.theme.textDim
                font.pixelSize: 12
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
        }

        Item { Layout.fillHeight: true }
    }

    // 未保存关闭确认：状态由桥接 pendingCloseId 驱动，确认/取消都回到桥接，不在本文件关文档。
    Dialog {
        id: closeDialog
        modal: true
        anchors.centerIn: parent
        width: 340
        title: qsTr("Unsaved changes")
        standardButtons: Dialog.NoButton

        property bool syncing: false

        onOpened: syncing = true
        onClosed: syncing = false

        Binding {
            target: closeDialog
            property: "visible"
            value: aprilx.pendingCloseId.length > 0
        }

        contentItem: ColumnLayout {
            spacing: 10

            Text {
                text: qsTr("Close %1 without saving?").arg(aprilx.pendingCloseTitle)
                color: root.theme.text
                font.pixelSize: 12
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Item { Layout.fillWidth: true }

                AprXButton {
                    text: qsTr("Cancel")
                    onClicked: aprilx.cancelClose()
                }
                AprXButton {
                    text: qsTr("Discard && Close")
                    danger: true
                    onClicked: aprilx.confirmClose()
                }
            }
        }

        background: Rectangle {
            radius: 8
            color: root.theme.panel
            border.width: 1
            border.color: root.theme.border
        }
    }
}
