pragma ComponentBehavior: Bound

import QtQuick
import QtMultimedia
import base

Popup {
    id: control
    width: Theme.d * 22
    height: Theme.d * 26

    signal toggleMute

    property bool isVideoMuted

    LabeledDeviceSelector {
        id: cameraSelectorLabel
        text: qsTr("Camera")
        iconPath: control.isVideoMuted ? Icons.cameraOff : Icons.cameraOn
        isSwitchChecked: true
        isSwitchVisible: false
        accessibleId: "conference.camera.preview.device"
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
        }

        CameraSelector {
            Accessible.id: "conference.camera.preview.select"
        }
    }

    CameraPreview {
        videoSink: videoOutput.videoSink
        isActive: control.opened
    }

    VideoOutput {
        id: videoOutput
        fillMode: VideoOutput.PreserveAspectFit
        visible: VideoManager.cameraError === ""
        anchors {
            top: cameraSelectorLabel.bottom
            bottom: muteButton.top
            left: parent.left
            right: parent.right
        }

        // Show like a mirror
        transform: Scale {
            origin.x: videoOutput.width / 2
            xScale: -1
        }

        Accessible.id: "conference.camera.preview"
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("Camera preview")
    }

    CameraErrorLabel {
        id: cameraErrorLabel
        visible: control.opened && VideoManager.cameraError !== ""
        retryHint: qsTr("Close and reopen this preview to retry.")
        anchors {
            left: parent.left
            right: parent.right
            verticalCenter: videoOutput.verticalCenter
        }

        Accessible.id: "conference.camera.preview.error"
    }

    Button {
        id: muteButton
        highlighted: true
        text: control.isVideoMuted ? qsTr("Enable camera") : qsTr("Disable camera")
        anchors {
            bottom: parent.bottom
            left: parent.left
            right: parent.right
        }

        onClicked: () => control.toggleMute()

        Accessible.id: "conference.camera.preview.mute"
    }
}
