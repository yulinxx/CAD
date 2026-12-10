import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

// 标签输入行：失焦/回车提交一次 edited 信号（避免逐键改名触发模型刷新）。
RowLayout {
    id: root

    property var theme: Theme {}
    property string label: ""
    property string value: ""
    property string placeholder: ""

    signal edited(string newValue)

    spacing: 8

    Text {
        text: root.label
        color: root.theme.text
        font.pixelSize: 12
        Layout.preferredWidth: 86
        elide: Text.ElideRight
    }

    TextField {
        id: field
        text: root.value
        placeholderText: root.placeholder
        font.pixelSize: 12
        Layout.fillWidth: true
        selectByMouse: true

        background: Rectangle {
            radius: 5
            color: root.theme.panel
            border.width: 1
            border.color: field.activeFocus ? root.theme.accent : root.theme.border
        }

        onEditingFinished: root.edited(text)
        Binding {
            target: field
            property: "text"
            value: root.value
            when: !field.activeFocus
        }
    }
}
