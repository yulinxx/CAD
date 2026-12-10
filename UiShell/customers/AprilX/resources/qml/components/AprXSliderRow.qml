import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

// 参数滑杆行：标签 + 滑杆 + 数值。范围以外的修饰全部在这里，面板只声明含义（复用）。
RowLayout {
    id: root

    property var theme: Theme {}
    property string label: ""
    property real value: 0
    property real from: 0
    property real to: 100
    property real stepSize: 1
    property int decimals: 0
    property string suffix: ""
    property bool enabledEdit: true

    signal edited(real newValue)

    spacing: 8

    Text {
        text: root.label
        color: root.theme.text
        font.pixelSize: 12
        Layout.preferredWidth: 86
        elide: Text.ElideRight
    }

    Slider {
        id: slider
        from: root.from
        to: root.to
        stepSize: root.stepSize
        enabled: root.enabledEdit
        Layout.fillWidth: true
        onMoved: root.edited(value)

        // 拖动会以命令方式改写 Slider.value 并断开普通绑定，故用 Binding 在未按下时持续同步。
        Binding {
            target: slider
            property: "value"
            value: root.value
            when: !slider.pressed
        }

        background: Rectangle {
            y: parent.height / 2 - 2
            height: 4
            radius: 2
            color: root.theme.border

            Rectangle {
                width: slider.visualPosition * parent.width
                height: parent.height
                radius: 2
                color: root.theme.accent
            }
        }

        handle: Rectangle {
            x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
            y: slider.topPadding + slider.availableHeight / 2 - height / 2
            width: 16
            height: 16
            radius: 8
            color: slider.pressed ? root.theme.accent : root.theme.panel
            border.width: 2
            border.color: root.theme.accent
        }
    }

    Text {
        text: Number(root.value).toFixed(root.decimals) + root.suffix
        color: root.theme.text
        font.pixelSize: 12
        font.bold: true
        horizontalAlignment: Text.AlignRight
        Layout.preferredWidth: 64
    }
}
