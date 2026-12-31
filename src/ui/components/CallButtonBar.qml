pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls.impl
import QtQuick.Controls.Material
import base

Item {
    id: control
    implicitHeight: 64

    signal hangupClicked
    signal acceptCallClicked

    property CallItem callItem
    property alias jitsiButtonVisible: videoMuteButton.visible

    readonly property int callId: control.callItem?.callId ?? -1
    readonly property string accountId: control.callItem?.accountId ?? ""
    readonly property bool showHoldButton: control.callItem?.showHoldButton ?? true
    readonly property bool isEstablished: control.callItem?.isEstablished ?? false
    readonly property bool isInProgress: control.callItem?.isInProgress ?? false
    readonly property bool isHolding: control.callItem?.isHolding ?? false
    readonly property bool isFinished: control.callItem?.isFinished ?? false
    readonly property bool isIncoming: control.callItem?.isIncoming ?? false
    readonly property bool hasCapabilityJitsi: control.callItem?.hasCapabilityJitsi ?? false
    readonly property int callDelay: control.callItem?.callDelay ?? -1

    readonly property int qualityLevel: control.callItem?.qualityLevel ?? SIPCallManager.QualityLevel.Low
    readonly property int securityLevel: control.callItem?.securityLevel ?? SIPCallManager.SecurityLevel.Low
    readonly property bool isSignalingEncrypted: control.callItem?.isSignalingEncrypted ?? false
    readonly property bool isMediaEncrypted: control.callItem?.isMediaEncrypted ?? false

    readonly property string codec: control.callItem?.codec ?? ""
    readonly property int codecClockRate: control.callItem?.codecClockRate ?? 0

    readonly property real txMos: control.callItem?.txMos ?? 0.0
    readonly property real txLossRate: control.callItem?.txLossRate ?? 0.0
    readonly property real txJitter: control.callItem?.txJitter ?? 0.0
    readonly property real txEffectiveDelay: control.callItem?.txEffectiveDelay ?? 0.0

    readonly property real rxMos: control.callItem?.rxMos ?? 0.0
    readonly property real rxLossRate: control.callItem?.rxLossRate ?? 0.0
    readonly property real rxJitter: control.callItem?.rxJitter ?? 0.0
    readonly property real rxEffectiveDelay: control.callItem?.rxEffectiveDelay ?? 0.0

    readonly property bool areInCallButtonsEnabled: control.isEstablished && !control.isFinished

    QtObject {
        id: internal

        property int elapsedSeconds

        function updateElapsedTime() {
            const callItem = control.callItem
            if (callItem) {
                internal.elapsedSeconds = ViewHelper.secondsDelta(callItem.establishedTime, new Date())
            } else {
                internal.elapsedSeconds = 0
            }
        }

        Component.onCompleted: () => internal.updateElapsedTime()

        readonly property Timer elapsedTimeTimer: Timer {
            running: !!control.callItem && !control.isFinished
            repeat: true
            interval: 100
            onTriggered: () => internal.updateElapsedTime()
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

    IconLabel {
        id: securityLevelIcon
        anchors {
            left: parent.left
            leftMargin: 20
            verticalCenter: parent.verticalCenter
        }
        icon {
            width: 28
            height: 28
            source: {
                switch (control.securityLevel) {
                    case SIPCallManager.SecurityLevel.Low:
                        return Icons.securityLow
                    case SIPCallManager.SecurityLevel.Medium:
                        return Icons.securityMedium
                    case SIPCallManager.SecurityLevel.High:
                        return Icons.securityHigh
                }
                throw new Error("Unknown security level value: " + control.securityLevel)
            }
        }

        Accessible.id: "call.buttonbar.security.level"
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("Call security level")
        Accessible.description: qsTr("Security level of the ongoing call")

        HoverHandler {
            id: securityLevelHoverHandler

            property Popup securityLevelPopup: Popup {
                y: securityLevelIcon.height

                Column {
                    id: securityLevelColumn
                    spacing: 8

                    Accessible.id: "call.buttonbar.security.details"
                    Accessible.role: Accessible.Grouping
                    Accessible.name: qsTr("Call security details")
                    Accessible.description: qsTr("Detailed call security status: %1 / %2").arg(securityLevelColumn.signalEncryptionValue).arg(securityLevelColumn.mediaEncryptedValue)

                    property string signalEncryptionValue: control.isSignalingEncrypted
                                                           ? qsTr("signaling encrypted")
                                                           : qsTr("signaling unencrypted")
                    property string mediaEncryptedValue: control.isMediaEncrypted
                                                         ? qsTr("media encrypted")
                                                         : qsTr("media unencrypted")

                    IconLabel {
                        id: signalingEncryption
                        text: securityLevelColumn.signalEncryptionValue
                        spacing: 4
                        color: Theme.primaryTextColor
                        icon {
                            source: control.isSignalingEncrypted ? Icons.securityHigh : Icons.securityLow
                            width: 24
                            height: 24
                        }

                        Accessible.ignored: true
                    }

                    IconLabel {
                        id: mediaEncryption
                        text: securityLevelColumn.mediaEncryptedValue
                        spacing: 4
                        color: Theme.primaryTextColor
                        icon {
                            source: control.isMediaEncrypted ? Icons.securityHigh : Icons.securityLow
                            width: 24
                            height: 24
                        }

                        Accessible.ignored: true
                    }
                }
            }

            onHoveredChanged: () => {
                const popup = securityLevelHoverHandler.securityLevelPopup
                if (securityLevelHoverHandler.hovered) {
                    popup.open()
                } else {
                    popup.close()
                }
            }
        }
    }

    IconLabel {
        id: callQualityIcon
        anchors {
            left: securityLevelIcon.right
            leftMargin: 20
            verticalCenter: parent.verticalCenter
        }
        icon {
            width: 24
            height: 24
            source: {
                switch (control.qualityLevel) {
                    case SIPCallManager.QualityLevel.Low:
                        return Icons.callQualityLow
                    case SIPCallManager.QualityLevel.Medium:
                        return Icons.callQualityMed
                    case SIPCallManager.QualityLevel.High:
                        return Icons.callQualityHigh
                }
                throw new Error("Unknown quality level value: " + control.qualityLevel)
            }
        }

        Accessible.id: "call.buttonbar.quality"
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("Call quality")
        Accessible.description: qsTr("Quality of the ongoing call")

        HoverHandler {
            id: callQualityHoverHandler

            property Popup qualityLevelPopup: Popup {
                padding: 20
                y: callQualityIcon.height

                Column {
                    spacing: 16

                    Row {
                        spacing: 22

                        Column {
                            id: txCol
                            spacing: 8

                            Accessible.id: "call.buttonbar.statistics.tx"
                            Accessible.role: Accessible.Grouping
                            Accessible.name: qsTr("Transmission statistics")
                            Accessible.description: qsTr("Call quality metrics")

                            Label {
                                text: qsTr("Transmit")
                                font {
                                    weight: Font.DemiBold
                                    pixelSize: Theme.fontSizeMedium
                                }

                                Accessible.ignored: true
                            }

                            Row {
                                spacing: 8
                                Label {
                                    id: txMosLabel
                                    text: qsTr("MOS")

                                    Accessible.ignored: true
                                }
                                Label {
                                    id: txMosValue
                                    color: Theme.secondaryTextColor
                                    text: (control.txMos).toFixed(2)

                                    Accessible.ignored: true
                                }

                                Accessible.id: "call.buttonbar.statistics.tx.mos"
                                Accessible.role: Accessible.StaticText
                                Accessible.name: qsTr("Mean opinion score")
                                Accessible.description: qsTr("Numerical metric assessing transmission-side voice call quality: %1").arg(txMosValue.text)
                            }
                            Row {
                                spacing: 8
                                Label {
                                    id: txLossLabel
                                    text: qsTr("Packet loss")

                                    Accessible.ignored: true
                                }
                                Label {
                                    id: txLossValue
                                    color: Theme.secondaryTextColor
                                    text: Math.round(control.txLossRate) + "%"

                                    Accessible.ignored: true
                                }

                                Accessible.id: "call.buttonbar.statistics.tx.loss"
                                Accessible.role: Accessible.StaticText
                                Accessible.name: txLossLabel.text
                                Accessible.description: qsTr("%1% of packets lost in transmission").arg(txLossValue.text)
                            }
                            Row {
                                spacing: 8
                                Label {
                                    id: txJitterLabel
                                    text: qsTr("Jitter")

                                    Accessible.ignored: true
                                }
                                Label {
                                    id: txJitterValue
                                    color: Theme.secondaryTextColor
                                    text: Math.round(control.txJitter) + " ms"

                                    Accessible.ignored: true
                                }

                                Accessible.id: "call.buttonbar.statistics.tx.jitter"
                                Accessible.role: Accessible.StaticText
                                Accessible.name: txJitterLabel.text
                                Accessible.description: qsTr("Amount of transmission side jitter: %1").arg(txJitterValue.text)
                            }
                            Row {
                                spacing: 8
                                Label {
                                    id: txDelayLabel
                                    text: qsTr("Effective delay")

                                    Accessible.ignored: true
                                }
                                Label {
                                    id: txDelayValue
                                    color: Theme.secondaryTextColor
                                    text: Math.round(control.txEffectiveDelay) + "ms"

                                    Accessible.ignored: true
                                }

                                Accessible.id: "call.buttonbar.statistics.tx.delay"
                                Accessible.role: Accessible.StaticText
                                Accessible.name: txDelayLabel.text
                                Accessible.description: qsTr("Effective transmission side call delay: %1").arg(txDelayValue.text)
                            }
                        }

                        Rectangle {
                            width: 1
                            height: txCol.height
                            color: Theme.borderColor
                        }

                        Column {
                            spacing: 8

                            Accessible.id: "call.buttonbar.statistics.rx"
                            Accessible.role: Accessible.StaticText
                            Accessible.name: qsTr("Receiver statistics")
                            Accessible.description: qsTr("Call quality metrics")

                            Label {
                                text: qsTr("Receive")
                                font {
                                    weight: Font.DemiBold
                                    pixelSize: Theme.fontSizeMedium
                                }

                                Accessible.ignored: true
                            }

                            Row {
                                spacing: 8
                                Label {
                                    id: rxMosLabel
                                    text: qsTr("MOS")

                                    Accessible.ignored: true
                                }
                                Label {
                                    id: rxMosValue
                                    color: Theme.secondaryTextColor
                                    text: (control.rxMos).toFixed(2)

                                    Accessible.ignored: true
                                }

                                Accessible.id: "call.buttonbar.statistics.rx.mos"
                                Accessible.role: Accessible.StaticText
                                Accessible.name: qsTr("Mean opinion score")
                                Accessible.description: qsTr("Numerical metric assessing receiver-side voice/video call quality: %1").arg(rxMosValue.text)
                            }
                            Row {
                                spacing: 8
                                Label {
                                    id: rxLossLabel
                                    text: qsTr("Packet loss")

                                    Accessible.ignored: true
                                }
                                Label {
                                    id: rxLossValue
                                    color: Theme.secondaryTextColor
                                    text: Math.round(control.rxLossRate) + "%"

                                    Accessible.ignored: true
                                }

                                Accessible.id: "call.buttonbar.statistics.rx.loss"
                                Accessible.role: Accessible.StaticText
                                Accessible.name: rxLossLabel.text
                                Accessible.description: qsTr("%1% of packets lost in receival").arg(rxLossValue.text)
                            }
                            Row {
                                spacing: 8
                                Label {
                                    id: rxJitterLabel
                                    text: qsTr("Jitter")

                                    Accessible.ignored: true
                                }
                                Label {
                                    id: rxJitterValue
                                    color: Theme.secondaryTextColor
                                    text: Math.round(control.rxJitter) + " ms"

                                    Accessible.ignored: true
                                }

                                Accessible.id: "call.buttonbar.statistics.rx.jitter"
                                Accessible.role: Accessible.StaticText
                                Accessible.name: rxJitterLabel.text
                                Accessible.description: qsTr("Amount of receiver side jitter: %1").arg(rxJitterValue.text)
                            }
                            Row {
                                spacing: 8
                                Label {
                                    id: rxDelayLabel
                                    text: qsTr("Effective delay")

                                    Accessible.ignored: true
                                }
                                Label {
                                    id: rxDelayValue
                                    color: Theme.secondaryTextColor
                                    text: Math.round(control.rxEffectiveDelay) + "ms"

                                    Accessible.ignored: true
                                }

                                Accessible.id: "call.buttonbar.statistics.rx.delay"
                                Accessible.role: Accessible.StaticText
                                Accessible.name: rxDelayLabel.text
                                Accessible.description: qsTr("Effective receiver side call delay: %1").arg(rxDelayValue.text)
                            }
                        }
                    }

                    Rectangle {
                        color: Theme.borderColor
                        height: 1
                        anchors {
                            left: parent.left
                            right: parent.right
                        }
                    }

                    Row {
                        spacing: 8
                        anchors.horizontalCenter: parent.horizontalCenter

                        Label {
                            id: codecLabel
                            text: qsTr("Codec")

                            Accessible.ignored: true
                        }
                        Label {
                            id: codecValue
                            text: qsTr("%1@%2 kHz").arg(control.codec).arg(Math.round(control.codecClockRate / 1000))
                            color: Theme.secondaryTextColor

                            Accessible.ignored: true
                        }

                        Accessible.id: "call.buttonbar.statistics.codec"
                        Accessible.role: Accessible.StaticText
                        Accessible.name: qsTr("Audio codec")
                        Accessible.description: qsTr("The currently used audio codec and frequency: %1").arg(codecValue.text)
                    }
                }
            }

            onHoveredChanged: () => {
                const popup = callQualityHoverHandler.qualityLevelPopup
                if (callQualityHoverHandler.hovered) {
                    popup.open()
                } else {
                    popup.close()
                }
            }
        }
    }

    Label {
        id: dtmfDebugLabel
        visible: control.callDelay > 0
        color: Theme.secondaryTextColor
        text: "⚠  " + control.callDelay + " ms"
        anchors {
            verticalCenter: parent.verticalCenter
            left: callQualityIcon.right
        }
    }

    Rectangle {
        id: elapsedTimeSeparator
        height: 32
        width: 1
        color: Theme.borderColor
        anchors {
            left: callQualityIcon.right
            leftMargin: 20
            verticalCenter: parent.verticalCenter
        }
    }

    IconLabel {
        id: elapsedTimeLabel
        color: Theme.secondaryTextColor
        text: ViewHelper.secondsToNiceText(internal.elapsedSeconds)
        spacing: 4
        anchors {
            left: elapsedTimeSeparator.right
            leftMargin: 20
            verticalCenter: parent.verticalCenter
        }
        icon {
            color: Theme.secondaryTextColor
            source: Icons.acceptTimeEvent
            width: 20
            height: 20
        }

        Accessible.id: "call.buttonbar.elapsed"
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr('Elapsed call time')
        Accessible.description: qsTr("The duration in seconds the call has been active for: %1").arg(ViewHelper.secondsToNiceText(internal.elapsedSeconds))
    }

    Row {
        spacing: Math.floor(Theme.d / 2)
        rightPadding: Math.floor(Theme.d / 2)
        leftPadding: Theme.d * 2

        anchors {
            top: parent.top
            bottom: parent.bottom
            right: parent.right
        }

        BarButton {
            id: favButton
            text: qsTr("Favorite")
            iconPath: Icons.folderFavorites
            toggled: confFavHelper.isFavorite
            onClicked: () => confFavHelper.toggleFavorite()

            SipFavoriteHelper {
                id: confFavHelper
                sipAddress: control.callItem?.phoneNumber ?? ""
            }
        }

        ButtonBarSeparator {}

        BarButton {
            id: holdButton
            toggleColorMode: BarButton.ToggleColorMode.Warn
            text: qsTr("Hold")
            iconPath: Icons.mediaPlaybackPause
            toggled: control.isHolding
            enabled: control.isEstablished && !control.isFinished
            visible: control.showHoldButton && control.isEstablished
            onClicked: () => SIPCallManager.toggleHoldCall(control.accountId, control.callId)

            Accessible.id: "call.buttonbar.hold-resume"
            Accessible.name: control.isHolding ? qsTr("Resume call") : qsTr("Hold call")
            Accessible.description: qsTr("Update the call hold state")
        }

        BarButton {
            id: muteButton
            toggled: !AudioManager.isAudioCaptureMuted
            enabled: control.isEstablished && !control.isFinished && !control.isHolding && !muteButton.micMuteLocked
            toggleColorMode: BarButton.ToggleColorMode.Warn
            text: qsTr("Microphone")
            iconPath: Icons.audioInputMicrophone
            tooltipText: muteButton.micMuteLocked
                         ? qsTr("Microphone mute locked by headset")
                         : ""
            onClicked: () => GlobalMuteState.toggleMute()

            readonly property bool micMuteLocked: ViewHelper.headsetDeviceProxy().muteLocked

            Accessible.id: "call.buttonbar.microphone"
            Accessible.name: AudioManager.isAudioCaptureMuted ? qsTr("Unmute microphone") : qsTr("Mute microphone")
            Accessible.description: muteButton.tooltipText || qsTr("Mute or unmute your audio input")
        }

        BarButton {
            id: videoMuteButton
            text: qsTr("Camera")
            iconPath: Icons.cameraVideo
            enabled: control.areInCallButtonsEnabled && !control.isHolding
            visible: ViewHelper.isJitsiAvailable && control.hasCapabilityJitsi && !VideoCallHelper.hasActiveVideoCall
            onClicked: () => {
                ViewHelper.nextMeetingStartFlags = IConferenceConnector.StartFlag.AudioActive | IConferenceConnector.StartFlag.VideoActive
                SIPCallManager.triggerCapability(control.accountId, control.callId, "jitsi:hangup")
            }

            Accessible.id: "call.buttonbar.camera"
            Accessible.name: videoMuteButton.toggled ? qsTr("Switch camera off") : qsTr("Switch camera on")
            Accessible.description: videoMuteButton.tooltipText || qsTr("Enable or disable your camera")
        }

        BarButton {
            id: screenShareButton
            text: qsTr("Screen")
            iconPath: Icons.inputTouchscreen
            enabled: control.areInCallButtonsEnabled && !control.isHolding
            visible: ViewHelper.isJitsiAvailable && control.hasCapabilityJitsi && !VideoCallHelper.hasActiveVideoCall
            onClicked: () => {
                if (GlobalInfo.useNewScreenSharingAPI()) {
                    screenShareMenu.popup(screenShareButton, 0, screenShareButton.height)
                } else {
                    ViewHelper.nextMeetingStartFlags = IConferenceConnector.StartFlag.AudioActive | IConferenceConnector.StartFlag.ScreenShareActive
                    SIPCallManager.triggerCapability(control.accountId, control.callId, "jitsi:hangup")
                }
            }

            Accessible.id: "call.buttonbar.screen"
            Accessible.name: screenShareButton.toggled ? qsTr("Stop sharing the screen") : qsTr("Share the screen")
            Accessible.description: screenShareButton.tooltipText || qsTr("Enable or disable screen sharing")

            Menu {
                id: screenShareMenu
                MenuItem {
                    icon.source: Icons.window
                    text: qsTr("Share window")
                    onTriggered: () => {
                        ViewHelper.nextMeetingStartFlags = IConferenceConnector.StartFlag.AudioActive | IConferenceConnector.StartFlag.WindowShareActive
                        SIPCallManager.triggerCapability(control.accountId, control.callId, "jitsi:hangup")
                    }
                }
                MenuItem {
                    icon.source: Icons.screen
                    text: qsTr("Share screen")
                    onTriggered: () => {
                        ViewHelper.nextMeetingStartFlags = IConferenceConnector.StartFlag.AudioActive | IConferenceConnector.StartFlag.ScreenShareActive
                        SIPCallManager.triggerCapability(control.accountId, control.callId, "jitsi:hangup")
                    }
                }
            }
        }

        BarButton {
            id: moreButton
            enabled: control.areInCallButtonsEnabled
            text: qsTr("More")
            iconPath: Icons.applicationMenu
            showDropdownButton: true
            onClicked: () => moreMenu.popup(moreButton, -moreMenu.width + moreButton.width, moreButton.height)
            onDropDownClicked: () => moreMenu.popup(moreButton, -moreMenu.width + moreButton.width, moreButton.height)

            Accessible.id: "call.buttonbar.more"
            Accessible.name: qsTr("More call options")
            Accessible.description: qsTr("Open sub menu with more call options")

            CallMoreMenu {
                id: moreMenu
            }
        }

        BarButton {
            id: acceptCallButton
            text: qsTr("Accept")
            iconPath: Icons.callStart
            toggled: true
            toggledColor: Theme.greenColor
            visible: !control.isEstablished && !control.isFinished && control.isIncoming

            Accessible.id: "call.buttonbar.accept"
            Accessible.name: qsTr("Accept call")
            Accessible.description: qsTr("Accept incoming call")

            onClicked: () => control.acceptCallClicked()
        }

        BarButton {
            id: hangupButton
            text: (!topBar.isEstablished && !topBar.isFinished && topBar.isIncoming) ? qsTr("Reject") : qsTr("Hang up")
            iconPath: Icons.callStop
            toggled: true
            toggledColor: Theme.redColor
            enabled: SIPCallManager.isConferenceMode || !control.isFinished

            Accessible.id: "call.buttonbar.hangup"
            Accessible.name: qsTr("Hangup call")
            Accessible.description: qsTr("End active call")

            onClicked: () => control.hangupClicked()
        }
    }
}
