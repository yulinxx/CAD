import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "components"

// 右侧激光面板（下）：参数控件绑到 aprilx.laser（LaserJobController），
// 启停按钮只发命令、可用性由控制器状态机决定（canStart/canPause/...），
// 本文件不实现任何状态迁移逻辑。
Rectangle {
    id: root

    property var theme: Theme {}
    readonly property var laser: aprilx.laser
    readonly property bool locked: laser.state === "running" || laser.state === "paused"

    color: theme.panel

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                text: qsTr("Laser Process")
                color: root.theme.text
                font.pixelSize: 13
                font.bold: true
                Layout.fillWidth: true
            }

            Rectangle {
                implicitWidth: stateLabel.implicitWidth + 16
                implicitHeight: 20
                radius: 10
                color: root.stateColor(root.laser.state)

                Text {
                    id: stateLabel
                    anchors.centerIn: parent
                    text: root.laser.state.toUpperCase()
                    color: "#ffffff"
                    font.pixelSize: 10
                    font.bold: true
                }
            }
        }

        AprXSliderRow {
            label: qsTr("Power")
            value: root.laser.powerPercent
            from: 1
            to: 100
            stepSize: 1
            suffix: " %"
            enabledEdit: !root.locked
            Layout.fillWidth: true
            onEdited: function(newValue) { root.laser.powerPercent = Math.round(newValue); }
        }

        AprXSliderRow {
            label: qsTr("Speed")
            value: root.laser.speedMmPerSec
            from: 10
            to: 1000
            stepSize: 5
            suffix: " mm/s"
            enabledEdit: !root.locked
            Layout.fillWidth: true
            onEdited: function(newValue) { root.laser.speedMmPerSec = newValue; }
        }

        AprXSliderRow {
            label: qsTr("Passes")
            value: root.laser.passes
            from: 1
            to: 20
            stepSize: 1
            enabledEdit: !root.locked
            Layout.fillWidth: true
            onEdited: function(newValue) { root.laser.passes = Math.round(newValue); }
        }

        AprXSliderRow {
            label: qsTr("Focus")
            value: root.laser.focusMm
            from: -20
            to: 20
            stepSize: 0.5
            decimals: 1
            suffix: " mm"
            enabledEdit: !root.locked
            Layout.fillWidth: true
            onEdited: function(newValue) { root.laser.focusMm = newValue; }
        }

        RowLayout {
            spacing: 8
            Layout.fillWidth: true

            Text {
                text: qsTr("Air assist")
                color: root.theme.text
                font.pixelSize: 12
                Layout.preferredWidth: 86
            }

            Switch {
                checked: root.laser.airAssist
                enabled: !root.locked
                onToggled: root.laser.airAssist = checked
            }
        }

        Text {
            visible: root.laser.state === "error" && root.laser.errorText.length > 0
            text: root.laser.errorText
            color: root.theme.danger
            font.pixelSize: 11
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        RowLayout {
            spacing: 6
            Layout.fillWidth: true

            AprXButton {
                text: qsTr("Preview")
                commandId: "laser.preview"
                Layout.fillWidth: true
            }
            AprXButton {
                text: qsTr("Start")
                accent: true
                commandId: "laser.start_process"
                enabled: root.laser.canStart
                Layout.fillWidth: true
            }
        }

        RowLayout {
            spacing: 6
            Layout.fillWidth: true

            AprXButton {
                text: qsTr("Pause")
                commandId: "laser.pause_process"
                enabled: root.laser.canPause
                Layout.fillWidth: true
            }
            AprXButton {
                text: qsTr("Resume")
                commandId: "laser.resume_process"
                enabled: root.laser.canResume
                Layout.fillWidth: true
            }
            AprXButton {
                text: qsTr("Stop")
                commandId: "laser.stop_process"
                enabled: root.laser.canStop
                Layout.fillWidth: true
            }
        }

        AprXButton {
            text: qsTr("Emergency Stop")
            danger: true
            commandId: "laser.emergency_stop"
            Layout.fillWidth: true
        }

        AprXButton {
            text: qsTr("Clear Error")
            visible: root.laser.state === "error"
            commandId: "laser.reset_error"
            Layout.fillWidth: true
        }

        Item { Layout.fillHeight: true }
    }

    function stateColor(state) {
        switch (state) {
        case "running": return theme.ok;
        case "paused": return theme.warn;
        case "error": return theme.danger;
        case "stopped": return theme.textDim;
        default: return theme.accent;
        }
    }
}
