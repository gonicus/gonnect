pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.impl
import QtQuick.Controls.Material
import base

Item {
    id: control
    implicitHeight: 64

    property bool isOnHold: false
    property bool isMuted: false
    property bool isVideoMuted: false
    property bool isSharingScreen: false
    property bool isTileView: false
    property bool isNativeVideoView: false
    property int viewMode: ConferenceVideoView.ViewMode.Grid
    property int tileSortStrategy: ConferenceTileProxyModel.SortStrategy.Alphabetical
    property bool isHandRaised: false
    property int phase: ConferencePhase.Idle
    property IConferenceConnector iConferenceConnector

    readonly property bool isVideoAvailable: control.iConferenceConnector?.isVideoAvailable ?? false
    readonly property bool isPreparing: control.phase === ConferencePhase.Preparing
    readonly property bool isInConference: [ ConferencePhase.WaitingInLobby,
                                             ConferencePhase.InConference
                                           ].includes(control.phase)

    signal setOnHold(value : bool)
    signal setAudioMuted(value : bool)
    signal setVideoMuted(value : bool)
    signal setScreenShare(value : bool, screen: bool)
    signal setViewMode(mode : int)
    signal setTileView(value : bool)
    signal setTileSortStrategy(strategy : int)
    signal setRaiseHand(value : bool)
    signal showVirtualBackgroundDialog
    signal openSetPasswordDialog
    signal openVideoQualityDialog
    signal openDialInInfoDialog(numbers : variant, code : string)
    signal openKnockedParticipantDialog(id : string, name : string)
    signal hangup
    signal finishForAll

    QtObject {
        id: internal

        property int elapsedSeconds
        property bool hasOngoingDateEvent: false
        property int minutesRemaining

        function updateElapsedTime() {
            const jitsiConn = control.iConferenceConnector

            if (jitsiConn) {
                internal.elapsedSeconds = ViewHelper.secondsDelta(jitsiConn.establishedDateTime(), new Date())
                internal.hasOngoingDateEvent = ViewHelper.hasOngoingDateEventByRoomName(jitsiConn.roomName)

                if (internal.hasOngoingDateEvent) {
                    const endTime = ViewHelper.endTimeForOngoingDateEventByRoomName(jitsiConn.roomName)
                    internal.minutesRemaining = Math.round((endTime.getTime() - Date.now()) / 60000)
                } else {
                    internal.minutesRemaining = 0
                }
            } else {
                internal.elapsedSeconds = 0
                internal.minutesRemaining = 0
                internal.hasOngoingDateEvent = false
            }
        }

        Component.onCompleted: () => internal.updateElapsedTime()

        readonly property Timer elapsedTimeTimer: Timer {
            running: control.isInConference
            repeat: true
            interval: 100
            onTriggered: () => internal.updateElapsedTime()
        }

        readonly property Connections conferenceConnections: Connections {
            target: control.iConferenceConnector
            function onDialInfoReceived(numbersMap : object, code : string) {
                control.openDialInInfoDialog(numbersMap, code)
            }
            function onParticipantKnocked(id : string, name : string) {
                control.openKnockedParticipantDialog(id, name)
            }
        }
    }

    Rectangle {
        id: topBorder
        height: 1
        color: Theme.borderColor
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
    }

    Column {
        id: roomNameColumn
        anchors {
            verticalCenter: parent.verticalCenter
            left: parent.left
            leftMargin: 20
        }

        Label {
            anchors.left: parent.left
            text: qsTr("Conference room")
            color: Theme.secondaryTextColor
        }

        Label {
            id: roomNameLabel
            text: control.iConferenceConnector.displayName || control.iConferenceConnector.conferenceName
            anchors.left: parent.left
        }
    }

    Rectangle {
        id: timeLabelSeparator
        height: 32
        width: 1
        color: Theme.borderColor
        anchors {
            left: roomNameColumn.right
            leftMargin: 20
            verticalCenter: parent.verticalCenter
        }
    }

    Column {
        id: timeLabelContainer
        width: remainingTimeLabel.visible
               ? Math.max(elapsedTimeLabel.implicitWidth, remainingTimeLabel.implicitWidth)
               : elapsedTimeLabel.implicitWidth
        anchors {
            verticalCenter: parent.verticalCenter
            left: timeLabelSeparator.right
            leftMargin: 20
        }

        IconLabel {
            id: elapsedTimeLabel
            color: Theme.secondaryTextColor
            text: ViewHelper.secondsToNiceText(internal.elapsedSeconds)
            spacing: 4
            icon {
                color: Theme.secondaryTextColor
                source: Icons.acceptTimeEvent
                width: 20
                height: 20
            }
        }

        Label {
            id: remainingTimeLabel
            visible: internal.hasOngoingDateEvent
            text: "(" + qsTr("%n minutes left", "", internal.minutesRemaining) + ")"
            color: Theme.secondaryTextColor
        }
    }

    Item {
        id: dummyFlickableWidthCalculator
        height: 1
        anchors {
            top: parent.top
            right: rightStickyButtonRow.left
            left: timeLabelContainer.right
            leftMargin: 20
        }
    }

    Flickable {
        id: rowFlickable
        enabled: control.isInConference && !control.isPreparing
        implicitWidth: Math.min(dummyFlickableWidthCalculator.width, buttonRow.implicitWidth)
        contentWidth: buttonRow.implicitWidth
        clip: true
        anchors {
            top: parent.top
            bottom: parent.bottom
            right: rightStickyButtonRow.left
        }

        ScrollBar.horizontal: ScrollBar {
            height: 5
            policy: rowFlickable.contentWidth > rowFlickable.width ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        }

        Row {
            id: buttonRow
            spacing: Math.floor(Theme.d / 2)

            anchors {
                top: parent.top
                bottom: parent.bottom
            }

            BarButton {
                id: favButton
                text: qsTr("Favorite")
                iconPath: Icons.folderFavorites
                toggled: confFavHelper.isFavorite
                onClicked: () => confFavHelper.toggleFavorite()

                ConferenceFavoriteHelper {
                    id: confFavHelper
                    roomName: control.iConferenceConnector?.conferenceName ?? ""
                }
            }

            ButtonBarSeparator {}

            BarButton {
                id: raiseHandButton
                visible: control.iConferenceConnector.hasCapability(IConferenceConnector.Capability.RaiseHand)
                enabled: !control.isOnHold
                text: qsTr("Raise")
                iconPath: Icons.transformBrowse
                toggled: control.isHandRaised
                onClicked: () => control.setRaiseHand(!control.isHandRaised)

                Accessible.name: control.isHandRaised ? qsTr("Lower hand") : qsTr("Raise hand")
            }

            BarButton {
                id: tileViewButton
                visible: control.isNativeVideoView
                         || control.iConferenceConnector.hasCapability(IConferenceConnector.Capability.TileView)
                enabled: !control.isOnHold
                text: qsTr("View")
                iconPath: {
                    if (control.isNativeVideoView) {
                        return control.viewMode === ConferenceVideoView.ViewMode.Stage
                                ? Icons.viewLeftNew
                                : Icons.viewGrid
                    }

                    return control.isTileView ? Icons.viewLeftNew : Icons.viewGrid
                }
                showDropdownButton: control.isNativeVideoView

                onDropDownClicked: () => viewMenu.open()
                onClicked: () => {
                               if (control.isNativeVideoView) {
                                   viewMenu.open()
                               } else {
                                   control.setTileView(!control.isTileView)
                               }
                           }

                ConferenceViewMenu {
                    id: viewMenu
                    x: tileViewButton.width / 2 - viewMenu.width / 2
                    y: tileViewButton.height
                    viewMode: control.viewMode
                    sortStrategy: control.tileSortStrategy

                    onViewModeSelected: mode => control.setViewMode(mode)
                    onSortStrategySelected: strategy => control.setTileSortStrategy(strategy)
                }
            }

            ButtonBarSeparator {}

            BarButton {
                id: holdButton
                visible: control.iConferenceConnector.hasCapability(IConferenceConnector.Capability.Holdable)
                toggled: control.isOnHold
                toggleColorMode: BarButton.ToggleColorMode.Warn
                text: qsTr("Hold")
                iconPath: Icons.mediaPlaybackPause
                onClicked: () => control.setOnHold(!control.isOnHold)

                Accessible.name: control.isOnHold ? qsTr("Resume") : qsTr("Hold")
                Accessible.description: qsTr("Update the conference hold state")
            }

            BarButton {
                id: muteButton
                visible: control.iConferenceConnector.hasCapability(IConferenceConnector.Capability.AudioMute)
                enabled: !control.isOnHold && !muteButton.micMuteLocked
                toggled: !control.isMuted
                toggleColorMode: BarButton.ToggleColorMode.Warn
                text: qsTr("Microphone")
                iconPath: Icons.audioInputMicrophone
                tooltipText: muteButton.micMuteLocked
                    ? qsTr("Microphone mute locked by headset")
                    : ""

                onClicked: () =>  control.setAudioMuted(!control.isMuted)

                readonly property bool micMuteLocked: ViewHelper.headsetDeviceProxy().muteLocked

                Accessible.name: control.isMuted ? qsTr("Unmute microphone") : qsTr("Mute microphone")
            }

            BarButton {
                id: cameraMuteButton
                visible: control.iConferenceConnector.hasCapability(IConferenceConnector.Capability.VideoMute)
                         && control.isVideoAvailable
                enabled: !control.isOnHold
                toggled: !control.isVideoMuted
                toggleColorMode: BarButton.ToggleColorMode.Warn
                text: qsTr("Camera")
                iconPath: Icons.cameraVideo
                showDropdownButton: true

                onClicked: () => control.setVideoMuted(!control.isVideoMuted)
                onDropDownClicked: () => previewSelector.open()

                Accessible.name: control.isVideoMuted ? qsTr("Enable camera") : qsTr("Disable camera")

                CameraPreviewSelector {
                    id: previewSelector
                    isVideoMuted: control.isVideoMuted
                    x: cameraMuteButton.width / 2 - previewSelector.width / 2
                    y: cameraMuteButton.height

                    onToggleMute: () => control.setVideoMuted(!control.isVideoMuted)
                }
            }

            BarButton {
                id: cameraDeniedPseudoButton
                visible: control.iConferenceConnector.hasCapability(IConferenceConnector.Capability.VideoMute)
                         && VideoManager.isCameraAccessDenied
                text: qsTr("Camera")
                iconPath: Icons.cameraOff
                iconColor: Theme.secondaryInactiveTextColor
                showIndicatorBadge: true
                tooltipText: qsTr("Camera access denied. Allow it via system settings.")

                Accessible.name: qsTr("Camera not available")
            }

            BarButton {
                id: screenShareButton
                visible: control.iConferenceConnector.hasCapability(IConferenceConnector.Capability.ScreenShare)
                enabled: !control.isOnHold
                text: qsTr("Screen")
                toggled: control.isSharingScreen
                toggleColorMode: BarButton.ToggleColorMode.Warn
                iconPath: Icons.inputTouchscreen
                onClicked: () => {
                    if (control.isSharingScreen) {
                        control.setScreenShare(false, false)
                    } else {
                        if (GlobapopuplInfo.useNewScreenSharingAPI()) {
                            screenShareMenu.popup(screenShareButton, 0, screenShareButton.height)
                        } else {
                            control.setScreenShare(true, true)
                        }
                    }
                }

                Accessible.name: control.isSharingScreen ? qsTr("Stop sharing") : qsTr("Share screen")

                Menu {
                    id: screenShareMenu
                    MenuItem {
                        icon.source: Icons.window
                        text: qsTr("Share window")
                        onTriggered: () => {
                            control.setScreenShare(true, false)
                        }
                    }
                    MenuItem {
                        icon.source: Icons.screen
                        text: qsTr("Share screen")
                        onTriggered: () => {
                            control.setScreenShare(true, true)
                        }
                    }
                }
            }

            BarButton {
                id: moreButton
                enabled: !control.isOnHold
                text: qsTr("More")
                showDropdownButton: true
                iconPath: Icons.applicationMenu
                onClicked: () => moreMenu.popup(moreButton, -moreMenu.width + moreButton.width, moreButton.height)
                onDropDownClicked: () => moreMenu.popup(moreButton, -moreMenu.width + moreButton.width, moreButton.height)

                ConferenceMoreMenu {
                    id: moreMenu
                    iConferenceConnector: control.iConferenceConnector

                    onOpenSetPasswordDialog: () => control.openSetPasswordDialog()
                    onOpenVideoQualityDialog: () => control.openVideoQualityDialog()
                    onShowVirtualBackgroundDialog: () => control.showVirtualBackgroundDialog()
                }
            }
        }
    }

    Row {
        id: rightStickyButtonRow
        spacing: Math.floor(Theme.d / 2)
        rightPadding: Math.floor(Theme.d / 2)

        anchors {
            top: parent.top
            bottom: parent.bottom
            right: parent.right
        }

        BarButton {
            id: hangupButton
            enabled: control.isInConference || control.isPreparing
            text: control.isPreparing ? qsTr("Cancel") : qsTr("Leave")
            iconPath: Icons.callStop
            toggled: true
            toggledColor: Theme.redColor

            onClicked: () => {
                const conn = control.iConferenceConnector

                if (conn.ownRole === ConferenceUser.Role.Moderator && conn.numberOfUsers > 1) {
                    leaveMenu.popup(hangupButton, -leaveMenu.width + hangupButton.width, hangupButton.height)
                } else {
                    control.hangup()
                }
            }

            Menu {
                id: leaveMenu

                MenuItem {
                    text: qsTr("Leave conference")
                    onClicked: () => control.hangup()
                }

                MenuItem {
                    text: qsTr("End conference for all")
                    onClicked: () => control.finishForAll()
                }
            }
        }
    }
}
