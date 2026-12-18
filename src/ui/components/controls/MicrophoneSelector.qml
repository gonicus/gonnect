pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import base

ComboBox {
    id: control
    implicitWidth: Theme.d * 20
    enabled: AudioManager.devices.length > 0
    valueRole: "id"
    textRole: "name"
    model: AudioManager.devices.filter(device => device.isInput)
    leftPadding: control.padding  + (control.showLevelMeter
                                     ? (levelMeter.anchors.leftMargin + levelMeter.width)
                                     : 0)

    property alias showLevelMeter: levelMeter.visible
    property alias meterLevel: levelMeter.level

    function updateCurrentIndex() {
        control.currentIndex = control.indexOfValue(AudioManager.captureDeviceId)
    }

    onActivated: () => AudioManager.captureDeviceId = control.currentValue

    Component.onCompleted: () => control.updateCurrentIndex()

    Accessible.name: qsTr("Microphone selection")
    Accessible.description: qsTr("Select the microphone that should be used")

    Connections {
        target: AudioManager
        function onCaptureDeviceIdChanged() { control.updateCurrentIndex() }
        function onDevicesChanged() { control.updateCurrentIndex() }
    }

    delegate: ItemDelegate {
        id: delg
        text: delg.name
        highlighted: control.highlightedIndex === delg.index
        anchors {
            left: parent?.left
            right: parent?.right
        }

        required property int index
        required property string name

        Accessible.name: delg.name
    }

    SmallLevelMeter {
        id: levelMeter
        visible: false
        width: 10
        anchors {
            left: parent.left
            top: parent.top
            bottom: parent.bottom
            margins: 8
        }

        Accessible.role: Accessible.Indicator
        Accessible.name: qsTr("Microphone input level")
    }
}
