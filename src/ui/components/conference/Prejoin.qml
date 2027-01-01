pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Material
import QtMultimedia
import base

Item {
    id: control

    required property bool isWaitingInLobby
    property bool isVideoActive
    property bool isAudioActive

    signal joinRequested(isVideoActive : bool, isAudioActive : bool)

    Item {
        id: videoContainer
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
            bottom: separatorLine.top
            margins: Theme.d * 2
        }

        CameraPreview {
            videoSink: videoOutput.videoSink
            isActive: control.isVideoActive
        }

        VideoOutput {
            id: videoOutput
            anchors.fill: parent
            fillMode: VideoOutput.PreserveAspectFit
            visible: control.isVideoActive && VideoManager.cameraError === ""
            width: Math.min(videoOutput.implicitWidth, videoContainer.width)
            height: Math.min(videoOutput.implicitHeight, videoContainer.height)

            // Show like a mirror
            transform: Scale {
                origin.x: videoOutput.width / 2
                xScale: -1
            }

            Accessible.id: "conference.prejoin.preview"
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("Camera preview")
        }

        CameraErrorLabel{
            id: cameraErrorLabel
            visible: control.isVideoActive && VideoManager.cameraError !== ""
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
                margins: Theme.d * 2
            }

            Accessible.id: "conference.prejoin.camera.error"
        }
    }

    Rectangle {
        id: separatorLine
        height: 1
        color: Theme.borderColor
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
            bottomMargin: Theme.d * 15
        }
    }

    Item {
        id: controlArea
        anchors {
            top: separatorLine.bottom
            bottom: parent.bottom
            left: parent.left
            right: parent.right
        }

        readonly property int minGap: Theme.d * 3
        readonly property int freeWidth: controlArea.width - leftItems.width - rightItems.width - controlArea.minGap
        readonly property int sideMargin: Util.clamp(controlArea.freeWidth / 2, 0, Theme.d * 6)

        Accessible.id: "conference.prejoin.controls"
        Accessible.role: Accessible.Grouping
        Accessible.name: control.isWaitingInLobby ? waitingLabel.text : qsTr("Check camera and audio")

        Row {
            id: leftItems
            spacing: Theme.d * 3
            anchors {
                left: parent.left
                leftMargin: controlArea.sideMargin
                verticalCenter: parent.verticalCenter
            }

            LabeledDeviceSelector {
                id: cameraSelectorLabel
                text: qsTr("Camera")
                iconPath: cameraSelectorLabel.isSwitchChecked ? Icons.cameraOn : Icons.cameraOff
                isSwitchChecked: control.isVideoActive
                accessibleId: "conference.prejoin.camera"
                anchors.verticalCenter: parent.verticalCenter

                onSwitchToggled: () => control.isVideoActive = cameraSelectorLabel.isSwitchChecked

                CameraSelector {
                    Accessible.id: "conference.prejoin.camera.select"
                }
            }

            LabeledDeviceSelector {
                id: micSelectorLabel
                text: qsTr("Microphone")
                iconPath: micSelectorLabel.isSwitchChecked ? Icons.audioInputMicrophone : Icons.microphoneSensitivityMuted
                isSwitchChecked: control.isAudioActive
                accessibleId: "conference.prejoin.microphone"
                anchors.verticalCenter: parent.verticalCenter

                onSwitchToggled: () => control.isAudioActive = micSelectorLabel.isSwitchChecked

                MicrophoneSelector {
                    id: micSelector
                    showLevelMeter: control.isAudioActive
                    meterLevel: micLevelMeter.level
                }

                AudioLevelMeter {
                    id: micLevelMeter
                    isActive: control.visible && control.isAudioActive
                }
            }
        }

        Row {
            id: rightItems
            anchors {
                right: parent.right
                rightMargin: controlArea.sideMargin
                verticalCenter: parent.verticalCenter
            }

            Button {
                id: joinButton
                visible: !control.isWaitingInLobby
                text: qsTr("Join")
                highlighted: true
                anchors.verticalCenter: parent.verticalCenter

                onClicked: () => control.joinRequested(control.isVideoActive, control.isAudioActive)

                Accessible.id: "conference.prejoin.join"
                Accessible.description: qsTr("Join the conference with the selected devices")
            }

            Label {
                id: waitingLabel
                visible: control.isWaitingInLobby
                text: qsTr("Waiting for a moderator to let you in...")
                anchors.verticalCenter: parent.verticalCenter

                Accessible.id: "conference.prejoin.waiting"
            }
        }
    }
}
