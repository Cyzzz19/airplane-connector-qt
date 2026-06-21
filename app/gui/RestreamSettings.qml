import QtQuick 2.9
import QtQuick.Controls 2.2
import QtQuick.Layouts 1.3
import QtQuick.Controls.Material 2.2

import StreamingPreferences 1.0
import RestreamManager 1.0
import RestreamGuiBackend 1.0

Flickable {
    id: restreamPage
    objectName: qsTr("Restream Settings")

    boundsBehavior: Flickable.OvershootBounds
    contentWidth: mainColumn.width
    contentHeight: mainColumn.height

    ScrollBar.vertical: ScrollBar {
        anchors {
            left: parent.right
            leftMargin: -10
        }
    }

    Column {
        id: mainColumn
        width: restreamPage.width
        padding: 10
        spacing: 12

        GroupBox {
            width: parent.width - parent.padding * 2
            padding: 12
            title: "<font color=\"skyblue\">" + qsTr("Restream Channels") + "</font>"
            font.pointSize: 12

            Column {
                anchors.fill: parent
                spacing: 8

                Repeater {
                    id: channelRepeater
                    model: RestreamGuiBackend.channelModel

                    GroupBox {
                        width: parent.width
                        padding: 10
                        title: "<font color=\"lightgreen\">" + qsTr("Channel") + " " + (index + 1) + "</font>"
                        font.pointSize: 11

                        property var channelData: modelData
                        property string channelId: modelData ? modelData.id : ""
                        property bool isRunning: modelData ? modelData.running : false

                        Column {
                            anchors.fill: parent
                            spacing: 6

                            RowLayout {
                                width: parent.width
                                spacing: 8

                                CheckBox {
                                    id: channelEnabledCheck
                                    text: qsTr("Enable")
                                    font.pointSize: 11
                                    checked: modelData ? modelData.enabled : false
                                    onCheckedChanged: {
                                        if (modelData) {
                                            var cfg = RestreamGuiBackend.getChannel(modelData.id)
                                            cfg.enabled = checked
                                            RestreamGuiBackend.updateChannel(cfg)
                                        }
                                    }
                                }

                                ComboBox {
                                    id: protocolCombo
                                    Layout.preferredWidth: 120
                                    font.pointSize: 11
                                    model: RestreamGuiBackend.protocolNames
                                    currentIndex: modelData ? modelData.protocol : 0
                                    onCurrentIndexChanged: {
                                        if (modelData) {
                                            var cfg = RestreamGuiBackend.getChannel(modelData.id)
                                            cfg.protocol = currentIndex
                                            RestreamGuiBackend.updateChannel(cfg)
                                        }
                                    }
                                }

                                ComboBox {
                                    id: modeCombo
                                    Layout.preferredWidth: 130
                                    font.pointSize: 11
                                    model: RestreamGuiBackend.modeNames
                                    currentIndex: modelData ? modelData.mode : 0
                                    onCurrentIndexChanged: {
                                        if (modelData) {
                                            var cfg = RestreamGuiBackend.getChannel(modelData.id)
                                            cfg.mode = currentIndex
                                            RestreamGuiBackend.updateChannel(cfg)
                                        }
                                    }
                                }

                                CheckBox {
                                    visible: protocolCombo.currentIndex >= 1 && protocolCombo.currentIndex <= 2
                                    text: qsTr("Server")
                                    font.pointSize: 11
                                    checked: modelData ? modelData.serverMode : false
                                    onCheckedChanged: {
                                        if (modelData) {
                                            var cfg = RestreamGuiBackend.getChannel(modelData.id)
                                            cfg.serverMode = checked
                                            RestreamGuiBackend.updateChannel(cfg)
                                        }
                                    }
                                    ToolTip.delay: 1000
                                    ToolTip.timeout: 5000
                                    ToolTip.visible: hovered
                                    ToolTip.text: qsTr("Listen for incoming connections instead of connecting out")
                                }

                                Button {
                                    text: isRunning ? qsTr("Stop") : qsTr("Start")
                                    font.pointSize: 11
                                    highlighted: isRunning
                                    onClicked: {
                                        if (isRunning) {
                                            RestreamGuiBackend.stopChannel(channelId)
                                        } else {
                                            RestreamGuiBackend.startChannel(channelId)
                                        }
                                    }
                                }

                                Item { Layout.fillWidth: true }

                                Button {
                                    text: qsTr("Delete")
                                    font.pointSize: 11
                                    onClicked: RestreamGuiBackend.removeChannel(channelId)
                                }
                            }

                            RowLayout {
                                width: parent.width
                                spacing: 6

                                Label {
                                    text: qsTr("Target URL:")
                                    font.pointSize: 11
                                    Layout.preferredWidth: 80
                                }

                                TextField {
                                    id: urlField
                                    Layout.fillWidth: true
                                    font.pointSize: 11
                                    text: modelData ? modelData.targetUrl : ""
                                    onEditingFinished: {
                                        if (modelData) {
                                            var cfg = RestreamGuiBackend.getChannel(modelData.id)
                                            cfg.targetUrl = text
                                            RestreamGuiBackend.updateChannel(cfg)
                                        }
                                    }
                                }
                            }

                            RowLayout {
                                width: parent.width
                                spacing: 6
                                visible: protocolCombo.currentIndex >= 3

                                Label {
                                    text: qsTr("User:")
                                    font.pointSize: 11
                                    Layout.preferredWidth: 80
                                }

                                TextField {
                                    id: userField
                                    Layout.preferredWidth: 140
                                    font.pointSize: 11
                                    text: modelData ? (modelData.username || "") : ""
                                    onEditingFinished: {
                                        if (modelData) {
                                            var cfg = RestreamGuiBackend.getChannel(modelData.id)
                                            cfg.username = text
                                            RestreamGuiBackend.updateChannel(cfg)
                                        }
                                    }
                                }

                                Label {
                                    text: qsTr("Password:")
                                    font.pointSize: 11
                                }

                                TextField {
                                    id: passField
                                    Layout.preferredWidth: 140
                                    font.pointSize: 11
                                    echoMode: TextInput.Password
                                    text: modelData ? (modelData.password || "") : ""
                                    onEditingFinished: {
                                        if (modelData) {
                                            var cfg = RestreamGuiBackend.getChannel(modelData.id)
                                            cfg.password = text
                                            RestreamGuiBackend.updateChannel(cfg)
                                        }
                                    }
                                }
                            }

                            RowLayout {
                                width: parent.width
                                spacing: 6
                                visible: modeCombo.currentIndex === 1

                                Label { text: qsTr("Output:"); font.pointSize: 11; Layout.preferredWidth: 80 }

                                TextField {
                                    Layout.preferredWidth: 70
                                    font.pointSize: 11
                                    text: modelData ? (modelData.outputWidth > 0 ? modelData.outputWidth : 0) : 0
                                    onEditingFinished: {
                                        if (modelData) {
                                            var cfg = RestreamGuiBackend.getChannel(modelData.id)
                                            cfg.outputWidth = parseInt(text)
                                            RestreamGuiBackend.updateChannel(cfg)
                                        }
                                    }
                                }
                                Label { text: "x"; font.pointSize: 11 }

                                TextField {
                                    Layout.preferredWidth: 70
                                    font.pointSize: 11
                                    text: modelData ? (modelData.outputHeight > 0 ? modelData.outputHeight : 0) : 0
                                    onEditingFinished: {
                                        if (modelData) {
                                            var cfg = RestreamGuiBackend.getChannel(modelData.id)
                                            cfg.outputHeight = parseInt(text)
                                            RestreamGuiBackend.updateChannel(cfg)
                                        }
                                    }
                                }

                                Label { text: qsTr("Bitrate (kbps):"); font.pointSize: 11 }

                                TextField {
                                    Layout.preferredWidth: 80
                                    font.pointSize: 11
                                    text: modelData ? modelData.outputBitrate : 0
                                    onEditingFinished: {
                                        if (modelData) {
                                            var cfg = RestreamGuiBackend.getChannel(modelData.id)
                                            cfg.outputBitrate = parseInt(text)
                                            RestreamGuiBackend.updateChannel(cfg)
                                        }
                                    }
                                }
                            }

                            RowLayout {
                                width: parent.width
                                spacing: 6

                                Rectangle {
                                    width: 12; height: 12; radius: 6
                                    color: isRunning ? "lime" : "red"
                                }

                                Label {
                                    text: isRunning ? qsTr("Streaming") : qsTr("Stopped")
                                    font.pointSize: 11
                                    Layout.fillWidth: true
                                }
                            }
                        }
                    }
                }

                Button {
                    text: qsTr("+ Add Channel")
                    font.pointSize: 12
                    onClicked: {
                        RestreamGuiBackend.addChannel()
                        channelRepeater.model = RestreamGuiBackend.channelModel
                    }
                }
            }
        }
    }
}
