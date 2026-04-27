import QtQuick 2.9
import QtQuick.Controls 2.2
import QtQuick.Layouts 1.3
import QtQuick.Controls.Material 2.2

import RcGuiBackend 1.0

Flickable {
    id: rcConfigPage
    objectName: qsTr("RC Controller Config")

    property int configVersion: 0

    Connections {
        target: RcGuiBackend
        function onConfigUpdated(ch) { configVersion++ }
    }

    boundsBehavior: Flickable.OvershootBounds
    contentWidth: mainColumn.width
    contentHeight: mainColumn.height

    ScrollBar.vertical: ScrollBar {
        anchors {
            left: parent.right
            leftMargin: -10
        }
    }

    StackView.onActivated: {
        RcGuiBackend.refreshDevices()
        if (RcGuiBackend.deviceListModel.length > 0) {
            var idx = RcGuiBackend.activeDeviceIndex
            if (idx < 0) idx = 0
            RcGuiBackend.setActiveDeviceIndex(idx)
        }
        configVersion++
    }

    StackView.onDeactivating: {
        RcGuiBackend.stopMonitoring()
        RcGuiBackend.saveCurrentConfig()
    }

    Column {
        id: mainColumn
        width: rcConfigPage.width
        padding: 10
        spacing: 12

        GroupBox {
            width: parent.width - parent.padding * 2
            padding: 12
            title: "<font color=\"skyblue\">" + qsTr("Device Selection") + "</font>"
            font.pointSize: 12

            RowLayout {
                anchors.fill: parent
                spacing: 8

                ComboBox {
                    id: deviceComboBox
                    Layout.fillWidth: true
                    textRole: "name"
                    model: RcGuiBackend.deviceListModel

                    onCurrentIndexChanged: {
                        if (currentIndex >= 0) {
                            var item = RcGuiBackend.deviceListModel[currentIndex]
                            if (item) {
                                RcGuiBackend.startMonitoring(item.guid)
                            }
                        }
                    }

                    Component.onCompleted: {
                        currentIndex = RcGuiBackend.activeDeviceIndex
                        if (currentIndex < 0) currentIndex = 0
                    }
                }

                Button {
                    text: qsTr("Refresh")
                    onClicked: {
                        RcGuiBackend.refreshDevices()
                        deviceComboBox.currentIndex = RcGuiBackend.activeDeviceIndex
                        if (deviceComboBox.currentIndex < 0) {
                            deviceComboBox.currentIndex = 0
                        }
                        configVersion++
                    }
                }
            }
        }

        GroupBox {
            width: parent.width - parent.padding * 2
            padding: 12
            title: "<font color=\"skyblue\">" + qsTr("Channel Monitor") + "</font>"
            font.pointSize: 12

            Column {
                anchors.fill: parent
                spacing: 4

                RowLayout {
                    spacing: 6
                    Layout.fillWidth: true
                    Label { text: qsTr("Ch"); font.pointSize: 10; font.bold: true; Layout.preferredWidth: 30 }
                    Label { text: qsTr("Raw"); font.pointSize: 10; font.bold: true; Layout.preferredWidth: 60 }
                    Label { text: qsTr("Progress"); font.pointSize: 10; font.bold: true; Layout.fillWidth: true }
                    Label { text: qsTr("Mapped"); font.pointSize: 10; font.bold: true; Layout.preferredWidth: 60 }
                }

                Repeater {
                    model: 8

                    RowLayout {
                        spacing: 6
                        Layout.fillWidth: true
                        property real rv: {
                            var v = RcGuiBackend.channelRawValues
                            return v && v.length > index ? v[index] : 0.0
                        }
                        property real mv: {
                            var v = RcGuiBackend.channelMappedValues
                            return v && v.length > index ? v[index] : 0.0
                        }

                        Label {
                            text: "CH" + (index + 1)
                            font.pointSize: 10
                            Layout.preferredWidth: 30
                        }

                        Label {
                            text: (parent.rv * 100).toFixed(1) + "%"
                            font.pointSize: 10
                            Layout.preferredWidth: 60
                            horizontalAlignment: Text.AlignRight
                        }

                        ProgressBar {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 16
                            from: -1.0
                            to: 1.0
                            value: parent.mv
                        }

                        Label {
                            text: (parent.mv * 100).toFixed(1) + "%"
                            font.pointSize: 10
                            Layout.preferredWidth: 60
                            horizontalAlignment: Text.AlignRight
                        }
                    }
                }
            }
        }

        GroupBox {
            width: parent.width - parent.padding * 2
            padding: 12
            title: "<font color=\"skyblue\">" + qsTr("Channel Mapping") + "</font>"
            font.pointSize: 12

            Column {
                anchors.fill: parent
                spacing: 2

                RowLayout {
                    spacing: 6
                    Layout.fillWidth: true
                    Label { text: ""; Layout.preferredWidth: 30 }
                    Label { text: qsTr("Input"); font.pointSize: 10; font.bold: true; Layout.fillWidth: true }
                    Label { text: qsTr("SW"); font.pointSize: 10; font.bold: true; Layout.preferredWidth: 40 }
                    Label { text: qsTr("Target"); font.pointSize: 10; font.bold: true; Layout.fillWidth: true }
                    Label { text: qsTr("Inv"); font.pointSize: 10; font.bold: true; Layout.preferredWidth: 40 }
                }

                Repeater {
                    model: 8

                    RowLayout {
                        spacing: 6
                        Layout.fillWidth: true
                        property bool isSw: {
                            var cfg = RcGuiBackend.getChannelConfig(index)
                            return cfg.isSwitch !== undefined ? cfg.isSwitch : false
                        }

                        Label {
                            text: "CH" + (index + 1)
                            font.pointSize: 10
                            Layout.preferredWidth: 30
                        }

                        ComboBox {
                            Layout.fillWidth: true
                            visible: !parent.isSw
                            model: buildAxisModel()
                            textRole: "label"
                            currentIndex: {
                                var cfg = RcGuiBackend.getChannelConfig(index)
                                var val = cfg.axisIndex
                                if (val === undefined || val === null) val = index
                                return Math.min(val + 1, model.length - 1)
                            }
                            onCurrentIndexChanged: {
                                var cfg = RcGuiBackend.getChannelConfig(index)
                                cfg.axisIndex = currentIndex - 1
                                RcGuiBackend.setChannelConfig(index, cfg)
                            }
                            function buildAxisModel() {
                                var items = []
                                items.push({ "label": "None", "value": -1 })
                                for (var i = 0; i < 32; i++) {
                                    items.push({ "label": "Axis " + i, "value": i })
                                }
                                return items
                            }
                        }

                        ComboBox {
                            Layout.fillWidth: true
                            visible: parent.isSw
                            model: buildButtonModel()
                            textRole: "label"
                            currentIndex: {
                                var cfg = RcGuiBackend.getChannelConfig(index)
                                var val = cfg.buttonIndex
                                if (val === undefined || val === null) val = index - 4
                                return Math.min(val + 1, model.length - 1)
                            }
                            onCurrentIndexChanged: {
                                var cfg = RcGuiBackend.getChannelConfig(index)
                                cfg.buttonIndex = currentIndex - 1
                                RcGuiBackend.setChannelConfig(index, cfg)
                            }
                            function buildButtonModel() {
                                var items = []
                                items.push({ "label": "None", "value": -1 })
                                for (var i = 0; i < 16; i++) {
                                    items.push({ "label": "Btn " + i, "value": i })
                                }
                                return items
                            }
                        }

                        CheckBox {
                            Layout.preferredWidth: 40
                            checked: parent.isSw
                            onCheckedChanged: {
                                var cfg = RcGuiBackend.getChannelConfig(index)
                                cfg.isSwitch = checked
                                RcGuiBackend.setChannelConfig(index, cfg)
                            }
                        }

                        ComboBox {
                            Layout.fillWidth: true
                            model: ["LS_X", "LS_Y", "RS_X", "RS_Y", "LT", "RT"]
                            currentIndex: {
                                var cfg = RcGuiBackend.getChannelConfig(index)
                                var t = cfg.targetAnalog
                                if (t === undefined || t === null) return 0
                                if (t >= 0 && t <= 5) return t
                                return 0
                            }
                            onCurrentIndexChanged: {
                                var cfg = RcGuiBackend.getChannelConfig(index)
                                cfg.targetAnalog = currentIndex
                                RcGuiBackend.setChannelConfig(index, cfg)
                            }
                        }

                        CheckBox {
                            Layout.preferredWidth: 40
                            checked: {
                                var cfg = RcGuiBackend.getChannelConfig(index)
                                var val = cfg.inverted
                                return val !== undefined ? val : false
                            }
                            onCheckedChanged: {
                                var cfg = RcGuiBackend.getChannelConfig(index)
                                cfg.inverted = checked
                                RcGuiBackend.setChannelConfig(index, cfg)
                            }
                        }
                    }
                }
            }
        }

        GroupBox {
            width: parent.width - parent.padding * 2
            padding: 12
            title: "<font color=\"skyblue\">" + qsTr("Calibration") + "</font>"
            font.pointSize: 12

            Column {
                anchors.fill: parent
                spacing: 8

                Label {
                    text: qsTr("Select channel:")
                    font.pointSize: 11
                }

                ComboBox {
                    id: calChannelCombo
                    width: 100
                    model: ["CH1", "CH2", "CH3", "CH4", "CH5", "CH6", "CH7", "CH8"]
                }

                GridLayout {
                    columns: 2
                    columnSpacing: 10
                    rowSpacing: 8

                    Label { text: qsTr("Deadzone:") }
                    RowLayout {
                        Slider {
                            id: deadzoneSlider
                            from: 0.0
                            to: 0.5
                            stepSize: 0.01
                            value: {
                                var cfg = RcGuiBackend.getChannelConfig(calChannelCombo.currentIndex)
                                var val = cfg.deadzone
                                return val !== undefined ? val : 0.02
                            }
                            Layout.preferredWidth: 200
                            onValueChanged: {
                                var cfg = RcGuiBackend.getChannelConfig(calChannelCombo.currentIndex)
                                cfg.deadzone = value
                                RcGuiBackend.setChannelConfig(calChannelCombo.currentIndex, cfg)
                            }
                        }
                        Label { text: (deadzoneSlider.value * 100).toFixed(0) + "%" }
                    }

                    Label { text: qsTr("Scale:") }
                    RowLayout {
                        Slider {
                            id: scaleSlider
                            from: 0.1
                            to: 2.0
                            stepSize: 0.05
                            value: {
                                var cfg = RcGuiBackend.getChannelConfig(calChannelCombo.currentIndex)
                                var val = cfg.scale
                                return val !== undefined ? val : 1.0
                            }
                            Layout.preferredWidth: 200
                            onValueChanged: {
                                var cfg = RcGuiBackend.getChannelConfig(calChannelCombo.currentIndex)
                                cfg.scale = value
                                RcGuiBackend.setChannelConfig(calChannelCombo.currentIndex, cfg)
                            }
                        }
                        Label { text: scaleSlider.value.toFixed(2) }
                    }

                    Label { text: qsTr("Trim:") }
                    RowLayout {
                        Slider {
                            id: trimSlider
                            from: -1.0
                            to: 1.0
                            stepSize: 0.01
                            value: {
                                var cfg = RcGuiBackend.getChannelConfig(calChannelCombo.currentIndex)
                                var val = cfg.trim
                                return val !== undefined ? val : 0.0
                            }
                            Layout.preferredWidth: 200
                            onValueChanged: {
                                var cfg = RcGuiBackend.getChannelConfig(calChannelCombo.currentIndex)
                                cfg.trim = value
                                RcGuiBackend.setChannelConfig(calChannelCombo.currentIndex, cfg)
                            }
                        }
                        Label { text: trimSlider.value.toFixed(2) }
                    }

                    Label { text: qsTr("Invert:") }
                    CheckBox {
                        checked: {
                            var cfg = RcGuiBackend.getChannelConfig(calChannelCombo.currentIndex)
                            var val = cfg.inverted
                            return val !== undefined ? val : false
                        }
                        onCheckedChanged: {
                            var cfg = RcGuiBackend.getChannelConfig(calChannelCombo.currentIndex)
                            cfg.inverted = checked
                            RcGuiBackend.setChannelConfig(calChannelCombo.currentIndex, cfg)
                        }
                    }
                }
            }
        }

        RowLayout {
            width: parent.width - parent.padding * 2
            spacing: 8

            Button {
                text: qsTr("Reset to Default")
                onClicked: RcGuiBackend.resetToDefault()
            }

            Button {
                text: qsTr("Save Config")
                highlighted: true
                onClicked: RcGuiBackend.saveCurrentConfig()
            }
        }
    }
}
