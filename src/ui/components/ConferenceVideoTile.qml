pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Material
import QtQuick.Controls.impl
import base

Rectangle {
    id: control

    required property ConferenceVideoSource source
    required property string userId
    required property IConferenceConnector conferenceConnector

    // Color of the area the tile is placed on
    property color surroundingColor: Theme.backgroundColor

    readonly property bool isVideoMuted: internal.isOwn
                                         ? (!internal.isOwnVideoActive || internal.hasCameraError)
                                         : (control.source?.isMuted ?? true)

    QtObject {
        id: internal

        property ConferenceUser user

        readonly property bool isOwn: control.userId === control.conferenceConnector.ownId
        readonly property bool isOwnVideoActive: internal.isOwn
                                                 && control.conferenceConnector.isInConference
                                                 && control.conferenceConnector.isVideoAvailable
                                                 && !control.conferenceConnector.isVideoMuted
        readonly property bool hasCameraError: internal.isOwnVideoActive && VideoManager.cameraError !== ""
        readonly property string displayName: internal.user?.displayName ?? ""
        readonly property bool isHandRaised: internal.user?.isHandRaised ?? false
        readonly property Contact contact: (internal.user && internal.user.isAuthenticated && internal.user.email)
                                           ? ContactHelper.lookupByEmail(internal.user.email)
                                           : null
        readonly property bool isAudioMuted: internal.user?.isAudioMuted ?? false

        function updateUser() {
            internal.user = control.conferenceConnector.userById(control.userId)
        }

        Component.onCompleted: () => internal.updateUser()

        readonly property Connections confConnConnections: Connections {
            target: control.conferenceConnector
            function onNumberOfUsersChanged() { internal.updateUser() }
        }
    }

    implicitHeight: Theme.d * 18
    implicitWidth: Math.round(control.implicitHeight * 16 / 9)
    radius: Theme.d
    color: Theme.backgroundSecondaryColor

    onUserIdChanged: () => internal.updateUser()

    Accessible.role: Accessible.Graphic
    Accessible.name: internal.displayName || qsTr("Unnamed user")
    Accessible.description: [
        internal.isAudioMuted ? qsTr("Muted") : "",
        internal.isHandRaised ? qsTr("Hand raised") : ""
    ].filter(s => s !== "").join(", ")

    states: [
        State {
            name: "noVideo"
            when: control.isVideoMuted

            PropertyChanges {
                avatarImage.size: Math.round(control.height / 3)
                avatarImage.anchors.verticalCenterOffset: -(labelContainer.height + Theme.d) / 2
                labelContainer.anchors.topMargin: Theme.d
                labelBackground.visible: false
                nameLabel.font.pixelSize: 18
            }
            AnchorChanges {
                target: avatarImage
                anchors.left: undefined
                anchors.bottom: undefined
                anchors.horizontalCenter: control.horizontalCenter
                anchors.verticalCenter: control.verticalCenter
            }
            AnchorChanges {
                target: labelContainer
                anchors.left: undefined
                anchors.verticalCenter: undefined
                anchors.top: avatarImage.bottom
                anchors.horizontalCenter: control.horizontalCenter
            }
        }
    ]

    ConferenceVideoOutput {
        source: control.source
        videoSink: videoOutput.videoSink
        displayedHeight: control.isVideoMuted ? 0 : Math.round(videoOutput.height * Screen.devicePixelRatio)
    }

    CameraPreview {
        videoSink: videoOutput.videoSink
        isActive: internal.isOwnVideoActive
    }

    RoundedVideoOutput {
        id: videoOutput
        surroundingColor: control.surroundingColor
        anchors.fill: parent
        radius: control.radius
        visible: !control.isVideoMuted
        transform: Scale {
            origin.x: videoOutput.width / 2
            xScale: internal.isOwn ? -1 : 1
        }
    }

    AvatarImage {
        id: avatarImage
        //: Fallback initials for conference user; must not be > 2 chars
        initials: ViewHelper.initials(internal.displayName) || qsTr("?")
        source: internal.contact?.avatarUrl ?? ""
        size: Theme.d * 3
        anchors {
            left: control.left
            bottom: control.bottom
            margins: Theme.d
        }

        Accessible.ignored: true
    }

    CameraErrorLabel {
        visible: internal.hasCameraError
        anchors {
            top: indicatorRow.bottom
            left: control.left
            right: control.right
            margins: Theme.d
        }
    }

    Item {
        id: labelContainer
        implicitHeight: Math.max(verifiedIcon.height, nameLabel.height) + 2 * labelContainer.padding
        implicitWidth: labelRow.implicitWidth + 2 * labelContainer.padding
        anchors {
            verticalCenter: avatarImage.verticalCenter
            left: avatarImage.right
            leftMargin: Theme.d / 2
        }

        readonly property int padding: 4

        Rectangle {
            id: labelBackground
            color: Theme.backgroundColor
            opacity: 0.7
            radius: Theme.d / 2
            anchors.fill: parent
        }

        Row {
            id: labelRow
            anchors.centerIn: parent

            VerifiedIcon {
                id: verifiedIcon
                isVerified: internal.user?.isAuthenticated ?? false
                anchors.verticalCenter: parent.verticalCenter
            }

            Label {
                id: nameLabel
                text: internal.displayName || qsTr("Unnamed user")
                elide: Label.ElideRight
                font.weight: Font.Medium
                topPadding: Theme.d / 4
                bottomPadding: Theme.d / 4
                leftPadding: Theme.d / 2
                rightPadding: Theme.d / 2
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(nameLabel.implicitWidth,
                                control.isVideoMuted
                                ? control.width - 2 * Theme.d
                                : control.width - avatarImage.width - 3 * Theme.d)

                Accessible.ignored: true
            }
        }
    }

    Row {
        id: indicatorRow
        height: Theme.d * 3
        spacing: Theme.d / 2
        anchors {
            top: control.top
            right: control.right
            margins: Theme.d
        }

        Rectangle {
            id: mutedIndicator
            visible: internal.isAudioMuted
            width: mutedIndicator.height
            radius: mutedIndicator.width / 2
            color: Theme.backgroundColor
            anchors {
                top: parent.top
                bottom: parent.bottom
            }

            IconLabel {
                anchors.centerIn: parent
                icon {
                    source: Icons.microphoneSensitivityMuted
                    width: Theme.d * 1.5
                    height: Theme.d * 1.5
                    color: Theme.primaryTextColor
                }
            }

            Accessible.ignored: true
        }

        Rectangle {
            id: handIndicator
            visible: internal.isHandRaised
            width: handIndicator.height
            radius: handIndicator.width / 2
            color: Theme.backgroundColor
            anchors {
                top: parent.top
                bottom: parent.bottom
            }

            IconLabel {
                anchors.centerIn: parent
                icon {
                    source: Icons.transformBrowseFilled
                    width: Theme.d * 2
                    height: Theme.d * 2
                    color: Theme.primaryTextColor
                }
            }

            Accessible.ignored: true
        }
    }
}
