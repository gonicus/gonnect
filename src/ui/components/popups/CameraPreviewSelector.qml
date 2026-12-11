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
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
        }

        CameraSelector { }
    }

    CameraPreview {
        videoSink: videoOutput.videoSink
        isActive: control.opened
    }

    VideoOutput {
        id: videoOutput
        fillMode: VideoOutput.PreserveAspectFit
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
    }

    Button {
        id: muteButton
        highlighted: true
        text: control.isVideoMuted ? qsTr("Use camera") : qsTr("Mute camera")
        anchors {
            bottom: parent.bottom
            left: parent.left
            right: parent.right
        }

        onClicked: () => control.toggleMute()
    }
}
