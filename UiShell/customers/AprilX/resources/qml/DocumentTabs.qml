import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "components"

// 中心视图顶部标签条：多文档入口之一（另一入口在左侧 ScenePanel 文档列表）。
// 标签数据来自 DocumentListModel 角色，点击切换、× 关闭（脏文档经桥接确认），均不直接操作会话对象。
Rectangle {
    id: root

    property var theme: Theme {}

    color: theme.panelAlt

    Flickable {
        anchors.fill: parent
        contentWidth: row.implicitWidth
        contentHeight: height
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Row {
            id: row
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            spacing: 4
            leftPadding: 6
            topPadding: 5
            bottomPadding: 5

            Repeater {
                model: aprilx.documents

                Rectangle {
                    required property var model
                    width: tabRow.implicitWidth + 20
                    height: 28
                    radius: 6
                    color: model.active ? root.theme.panel : "transparent"
                    border.width: model.active ? 1 : 0
                    border.color: root.theme.accent

                    Row {
                        id: tabRow
                        anchors.centerIn: parent
                        spacing: 6

                        Rectangle {
                            width: 24
                            height: 15
                            radius: 3
                            anchors.verticalCenter: parent.verticalCenter
                            color: model.isThreeD ? root.theme.accent : root.theme.border
                            Text {
                                anchors.centerIn: parent
                                text: model.kind
                                color: model.isThreeD ? root.theme.accentText : root.theme.text
                                font.pixelSize: 9
                                font.bold: true
                            }
                        }

                        Text {
                            text: model.title
                            color: root.theme.text
                            font.pixelSize: 12
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        Text {
                            text: "●"
                            visible: model.dirty
                            color: root.theme.warn
                            font.pixelSize: 9
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        Button {
                            flat: true
                            width: 20
                            height: 20
                            anchors.verticalCenter: parent.verticalCenter
                            onClicked: aprilx.closeDocument(model.docId)
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Close")

                            background: Rectangle {
                                radius: 4
                                color: parent.hovered ? root.theme.border : "transparent"
                            }
                            contentItem: Text {
                                text: "×"
                                color: root.theme.textDim
                                font.pixelSize: 14
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        z: -1
                        Accessible.role: Accessible.Button
                        Accessible.name: model.title
                        Accessible.description: model.active ? qsTr("Active document") : qsTr("Activate document")
                        Accessible.onPressAction: aprilx.activateDocument(model.docId)
                        onClicked: aprilx.activateDocument(model.docId)
                    }
                }
            }

            AprXButton {
                text: qsTr("+ 2D")
                commandId: "doc.new_2d"
                height: 28
            }
            AprXButton {
                text: qsTr("+ 3D")
                commandId: "doc.new_3d"
                height: 28
            }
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
