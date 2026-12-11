pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import base

ComboBox {
    id: control
    implicitWidth: Theme.d * 20
    enabled: VideoManager.devices.length > 0
    valueRole: "id"
    textRole: "description"
    model: VideoManager.devices

    function updateCurrentIndex() {
        control.currentIndex = control.indexOfValue(VideoManager.selectedDeviceId)
    }

    onActivated: () => VideoManager.selectedDeviceId = control.currentValue

    Component.onCompleted: () => control.updateCurrentIndex()

    Connections {
        target: VideoManager
        function onSelectedDeviceIdChanged() { control.updateCurrentIndex() }
        function onDevicesChanged() { control.updateCurrentIndex() }
    }

    delegate: ItemDelegate {
        id: delg
        text: delg.description
        highlighted: control.highlightedIndex === delg.index
        anchors {
            left: parent?.left
            right: parent?.right
        }

        required property int index
        required property string description
    }
}
