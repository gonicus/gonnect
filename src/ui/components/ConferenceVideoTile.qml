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

    // Whether to show avatar, name and verified icon
    property bool isUserLabelVisible: true

    readonly property alias videoSourceRect: videoOutput.sourceRect
    readonly property bool isVideoMuted: internal.isOwn
                                         ? (!internal.isOwnVideoActive || internal.hasCameraError)
                                         : (control.source?.isMuted ?? true)

    QtObject {
        id: internal

        property ConferenceUser user

        // Sizes shrink interpolated between full and compact width threshold
        readonly property real compactWidth: Theme.d * 14
        readonly property real fullWidth: Theme.d * 24
        readonly property real sizeFactor: Util.clamp((control.width - internal.compactWidth) / (internal.fullWidth - internal.compactWidth),
                                                      0, 1)
        readonly property int margin: internal.interpolate(Theme.d / 2, Theme.d)
        readonly property int avatarGap: internal.interpolate(Theme.d / 4, Theme.d)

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
        readonly property bool isPinned: internal.user !== null
                                         && control.conferenceConnector.largeVideoUser === internal.user

        function updateUser() {
            internal.user = control.conferenceConnector.userById(control.userId)
        }

        Component.onCompleted: () => internal.updateUser()

        readonly property Connections confConnConnections: Connections {
            target: control.conferenceConnector
            function onNumberOfUsersChanged() { internal.updateUser() }
        }

        function interpolate(minimum : real, maximum : real) : real {
            return minimum + (maximum - minimum) * internal.sizeFactor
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
        internal.isHandRaised ? qsTr("Hand raised") : "",
        internal.isPinned ? qsTr("Pinned") : ""
    ].filter(s => s !== "").join(", ")

    states: [
        State {
            name: "noVideo"
            when: control.isVideoMuted

            PropertyChanges {
                avatarImage.size: Math.round(control.height / 3)
                avatarImage.anchors.verticalCenterOffset: -(labelContainer.height + internal.avatarGap) / 2
                labelContainer.anchors.topMargin: internal.avatarGap
                labelContainer.maximumWidth: control.width - 2 * internal.margin
                nameLabel.font.pixelSize: Math.round(internal.interpolate(Theme.fontSizeNormal, Theme.fontSizeMedium))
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
        visible: control.isUserLabelVisible
        //: Fallback initials for conference user; must not be > 2 chars
        initials: ViewHelper.initials(internal.displayName) || qsTr("?")
        source: internal.contact?.avatarUrl ?? ""
        size: internal.interpolate(Theme.d * 2, Theme.d * 3)
        anchors {
            left: control.left
            bottom: control.bottom
            margins: internal.margin
        }

        Accessible.ignored: true
    }

    CameraErrorLabel {
        visible: internal.hasCameraError
        anchors {
            top: indicatorRow.bottom
            left: control.left
            right: control.right
            margins: internal.margin
        }
    }

    Item {
        id: labelContainer
        visible: control.isUserLabelVisible
        implicitHeight: Math.max(verifiedIcon.height, nameLabel.height) + 2 * labelContainer.padding
        implicitWidth: labelRow.implicitWidth + 2 * labelContainer.padding
        anchors {
            verticalCenter: avatarImage.verticalCenter
            left: avatarImage.right
            leftMargin: Theme.d / 2
        }

        readonly property real padding: internal.interpolate(2, 4)
        property real maximumWidth: control.width
                                    - avatarImage.width
                                    - labelContainer.anchors.leftMargin
                                    - 2 * internal.margin

        Rectangle {
            id: labelBackground
            visible: !control.isVideoMuted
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
                size: internal.interpolate(Theme.d * 1.5, Theme.d * 2)
                isVerified: internal.user?.isAuthenticated ?? false
                anchors.verticalCenter: parent.verticalCenter
            }

            Label {
                id: nameLabel
                text: internal.displayName || qsTr("Unnamed user")
                elide: Label.ElideRight
                font.pixelSize: Math.round(internal.interpolate(Theme.fontSizeSmall, Theme.fontSizeNormal))
                font.weight: Font.Medium
                topPadding: internal.interpolate(1, Theme.d / 4)
                bottomPadding: internal.interpolate(1, Theme.d / 4)
                leftPadding: internal.interpolate(1, Theme.d / 2)
                rightPadding: internal.interpolate(1, Theme.d / 2)
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(Math.ceil(nameMetrics.advanceWidth) + nameLabel.leftPadding + nameLabel.rightPadding,
                                labelContainer.maximumWidth - verifiedIcon.width - 2 * labelContainer.padding)

                Accessible.ignored: true

                TextMetrics {
                    id: nameMetrics
                    font: nameLabel.font
                    text: nameLabel.text
                }
            }
        }
    }

    Row {
        id: indicatorRow
        height: internal.interpolate(Theme.d * 2, Theme.d * 3)
        spacing: Theme.d / 2
        anchors {
            top: control.top
            right: control.right
            margins: internal.margin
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
                    width: indicatorRow.height / 2
                    height: indicatorRow.height / 2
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
                    width: indicatorRow.height * 2 / 3
                    height: indicatorRow.height * 2 / 3
                    color: Theme.primaryTextColor
                }
            }

            Accessible.ignored: true
        }

        Rectangle {
            id: pinIndicator
            visible: internal.isPinned
            width: pinIndicator.height
            radius: pinIndicator.width / 2
            color: Theme.backgroundColor
            anchors {
                top: parent.top
                bottom: parent.bottom
            }

            IconLabel {
                anchors.centerIn: parent
                icon {
                    source: Icons.windowPin
                    width: indicatorRow.height / 2
                    height: indicatorRow.height / 2
                    color: Theme.primaryTextColor
                }
            }

            Accessible.ignored: true
        }
    }
}
