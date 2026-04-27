import QtQuick 2.9
import QtQuick.Controls 2.2
import QtQuick.Layouts 1.3

import RcGuiBackend 1.0

RowLayout {
    id: root

    property string channelName: "CH1"
    property real rawValue: 0.0
    property real mappedValue: 0.0
    property string targetLabel: ""

    spacing: 8

    Label {
        text: root.channelName
        font.pointSize: 11
        Layout.preferredWidth: 35
        Layout.alignment: Qt.AlignVCenter
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 18
        color: "#333"
        radius: 3

        Rectangle {
            id: barFill
            height: parent.height
            color: root.mappedValue >= 0 ? "#4CAF50" : "#F44336"
            radius: 3

            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter

            LayoutMirroring.enabled: root.mappedValue < 0 ? true : false
            LayoutMirroring.childrenInherit: true

            width: {
                var w = Math.abs(root.mappedValue) * parent.width
                if (w < 0) w = 0
                return w
            }
        }
    }

    Label {
        text: (root.mappedValue * 100).toFixed(1) + "%"
        font.pointSize: 10
        Layout.preferredWidth: 55
        Layout.alignment: Qt.AlignVCenter
        horizontalAlignment: Text.AlignRight
    }

    Label {
        text: root.targetLabel
        font.pointSize: 10
        color: "#888"
        Layout.preferredWidth: 35
        Layout.alignment: Qt.AlignVCenter
        visible: root.targetLabel !== ""
    }
}
