import QtQuick
import QtQuick.Layouts
import ".."

// 面板分区：标题行 + 内容列。default property 收下调用方声明的子项（合成）。
// 根用 Item 包裹并显式给出 implicitHeight，避免外层 ColumnLayout 把多余高度
// 平分到各分区的上方（内容下沉）；分区被拉高时内容保持顶部对齐，空白留底部。
Item {
    id: root

    property var theme: Theme {}
    property string title: ""
    default property alias content: body.data

    implicitWidth: col.implicitWidth
    implicitHeight: col.implicitHeight

    ColumnLayout {
        id: col
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Rectangle {
                implicitWidth: 3
                implicitHeight: 14
                radius: 1
                color: root.theme.accent
            }
            Text {
                text: root.title
                color: root.theme.text
                font.pixelSize: 12
                font.bold: true
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
        }

        ColumnLayout {
            id: body
            Layout.fillWidth: true
            spacing: 6
        }
    }
}
