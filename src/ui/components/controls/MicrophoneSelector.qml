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

    function updateCurrentIndex() {
        control.currentIndex = control.indexOfValue(AudioManager.captureDeviceId)
    }

    onActivated: () => AudioManager.captureDeviceId = control.currentValue

    Component.onCompleted: () => control.updateCurrentIndex()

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
    }
}
