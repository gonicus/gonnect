pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls.Material
import QtWebEngine
import QtWebChannel
import base

Item {
    id: control

    signal preparationCanceled

    readonly property int phase: {
        if (confConn.isInConference) {
            if (confConn.isWaitingInLobby) {
                return ConferencePhase.WaitingInLobby
            }
            return ConferencePhase.InConference
        }
        if (internal.pendingStart !== null) {
            return ConferencePhase.Preparing
        }
        if (authConn.enabled) {
            return ConferencePhase.Authenticating
        }
        if (internal.isWebViewLoaded) {
            return ConferencePhase.Leaving
        }
        return ConferencePhase.Idle
    }

    Settings {
        id: joinSettings
        location: ViewHelper.userConfigPath
        category: "jitsi"

        property bool isVideoActiveOnJoin: true
    }

    Settings {
        id: viewSettings
        location: ViewHelper.userConfigPath
        category: "conference"

        property int tileSortStrategy: ConferenceTileProxyModel.SortStrategy.Alphabetical
        property int viewMode: ConferenceVideoView.ViewMode.Grid
    }

    QtObject {
        id: internal

        property Button authButton
        property bool shareFullScreen
        property bool chatAutoOpened
        property bool isWebViewLoaded: false
        property var pendingStart: null

        readonly property bool isPreparing: control.phase === ConferencePhase.Preparing
        readonly property bool showLobbyScreen: [ ConferencePhase.Preparing,
                                                  ConferencePhase.WaitingInLobby
                                                ].includes(control.phase)
        readonly property bool showConferenceView: [ ConferencePhase.Preparing,
                                                     ConferencePhase.WaitingInLobby,
                                                     ConferencePhase.InConference,
                                                     ConferencePhase.Leaving
                                                   ].includes(control.phase)
        readonly property bool isLobbyScreenWanted: confConn.isLibJitsiMeetEnabled
                                                    && ![ ConferencePhase.WaitingInLobby,
                                                          ConferencePhase.InConference
                                                        ].includes(control.phase)
                                                    && ((GlobalCallState.globalCallState & ICallState.State.Migrating) === 0)

        function continueStart(meetingId : string, displayName : string, startFlags : int, callHistoryItem : variant, contact : variant) {
            upgradeRoomsAggregator.setWrappedContact(contact)
            confConn.setCallHistoryItem(callHistoryItem)

            if (!AuthManager.isJitsiAuthRequired || AuthManager.isJitsiRoomAuthenticated(meetingId)) {
                if (startFlags & IConferenceConnector.StartFlag.WindowShareActive) {
                    internal.shareFullScreen = false
                } else if (startFlags & IConferenceConnector.StartFlag.ScreenShareActive) {
                    internal.shareFullScreen = true
                }
                confConn.joinConference(meetingId, displayName, startFlags)
            } else {
                authConn.enabled = true
                authConn.displayName = displayName
                authConn.startFlags = startFlags
                AuthManager.authenticateJitsiRoom(meetingId)
            }
        }

        function joinPending(isVideoActive : bool, isAudioActive : bool) {
            const pending = internal.pendingStart
            const mediaFlags = IConferenceConnector.StartFlag.VideoActive | IConferenceConnector.StartFlag.AudioActive
            const videoFlag = isVideoActive ? IConferenceConnector.StartFlag.VideoActive : 0
            const audioFlag = isAudioActive ? IConferenceConnector.StartFlag.AudioActive : 0
            const startFlags = (pending.startFlags & ~mediaFlags) | videoFlag | audioFlag

            joinSettings.isVideoActiveOnJoin = isVideoActive

            internal.continueStart(pending.meetingId,
                                   pending.displayName,
                                   startFlags,
                                   pending.callHistoryItem,
                                   pending.contact)
            internal.pendingStart = null
        }

        function leave() {
            if (internal.isPreparing) {
                internal.pendingStart = null
                control.preparationCanceled()
            } else {
                confConn.leaveConference()
            }
        }

        function selectFirstDesktopSource(request, isScreen : bool) {
            const model = isScreen ? request.screensModel : request.windowsModel
            let isDone = false

            const finish = () => {
                isDone = true
                model.rowsInserted.disconnect(trySelect)
            }

            const trySelect = () => {
                if (isDone || model.rowCount() === 0) {
                    return
                }
                finish()
                if (isScreen) {
                    request.selectScreen(model.index(0, 0))
                } else {
                    request.selectWindow(model.index(0, 0))
                }
            }

            model.rowsInserted.connect(trySelect)
            trySelect()

            internal.desktopSourceTimeout.triggered.connect(function onTimeout() {
                internal.desktopSourceTimeout.triggered.disconnect(onTimeout)
                if (!isDone) {
                    console.warn(category, "No desktop source listed - cancelling screen sharing")
                    finish()
                    request.cancel()
                }
            })
            internal.desktopSourceTimeout.restart()
        }

        readonly property Timer desktopSourceTimeout: Timer {
            interval: 60 * 1000
        }
    }

    LoggingCategory {
        id: category
        name: "gonnect.qml.Conference"
        defaultLogLevel: LoggingCategory.Warning
    }

    states: [
        State {
            when: callSideBar.extended

            PropertyChanges {
                verticalDragbarDummyDragHandler.enabled: true
                verticalDragbarDummyHoverHandler.enabled: true
                verticalDragbarDummy.x: control.LayoutMirroring.enabled ? (1/4 * control.width) : (3/4 * control.width)
            }

            AnchorChanges {
                target: verticalDragbarDummy
                anchors.right: undefined
            }

            AnchorChanges {
                target: callListCard
                anchors.left: verticalDragbarDummy.right
            }
        }
    ]

    function startConference(meetingId : string, displayName : string, startFlags : int, callHistoryItem : variant, contact : variant) {
        internal.chatAutoOpened = false

        if (internal.isLobbyScreenWanted) {
            const videoFlag = joinSettings.isVideoActiveOnJoin ? IConferenceConnector.StartFlag.VideoActive : 0
            internal.pendingStart = {
                meetingId,
                displayName,
                startFlags: (startFlags & ~IConferenceConnector.StartFlag.VideoActive) | videoFlag,
                callHistoryItem,
                contact }
            VideoManager.acquireCameras()
            return
        }

        internal.continueStart(meetingId, displayName, startFlags, callHistoryItem, contact)
    }

    Connections {
        id: authConn
        enabled: false
        target: AuthManager

        property int startFlags
        property string displayName

        function onJitsiRoomAuthenticated(roomName : string) {
            authConn.enabled = false
            confConn.joinConference(roomName, authConn.displayName, authConn.startFlags)
        }
    }

    readonly property IConferenceConnector iConferenceConnector: JitsiConnector {
        id: confConn
        WebChannel.id: "jitsiConn"
    }

    Connections {
        target: confConn

        function onIsInConferenceChanged() {
            if (confConn.isInConference) {
                VideoManager.acquireCameras()

                webViewShutdownTimer.stop()

                // Toggle flag if we're still loaded to force a fresh view
                if (internal.isWebViewLoaded) {
                    internal.isWebViewLoaded = false
                }

                internal.isWebViewLoaded = true
            } else {
                if (internal.authButton) {
                    internal.authButton.enabled = true
                }

                if (internal.isWebViewLoaded) {
                    webViewShutdownTimer.restart()
                }
            }
        }
    }

    Loader {
        id: contentLoader
        sourceComponent: {
            if (!AuthManager.isAuthManagerInitialized) {
                return undefined
            }
            if (internal.showConferenceView && CertificateProfile.profile) {
                if ([ VideoManager.CameraAccessState.Unknown, VideoManager.CameraAccessState.Pending ].includes(VideoManager.cameraAccessState)) {
                    return waitingForCameraAccessComponent
                }
                return jitsiViewComponent
            }
            if (AuthManager.isJitsiAuthRequired && AuthManager.isWaitingForAuth) {
                return waitingForAuthComponent
            }
            if (!AuthManager.isJitsiAuthRequired || AuthManager.isOAuthAuthenticated) {
                return loggedInComponent
            }
            return loginComponent
        }

        anchors {
            top: parent.top
            bottom: parent.bottom
            left: parent.left
            right: callListCard.visible ? verticalDragbarDummy.left : parent.right
            rightMargin: callListCard.visible ? 0 : Theme.d * 2
        }
    }

    // This timer delays the disposal of our WebView, as killing it directly
    // harms existing GPU processes ("eglMakeCurrent failed ... EGL_BAD_DISPLAY")
    Timer {
        id: webViewShutdownTimer
        interval: 1700
        onTriggered: () => internal.isWebViewLoaded = false
    }

    Component {
        id: loginComponent

        Item {
            Column {
                spacing: 20
                anchors {
                    left: parent.left
                    right: parent.right
                    verticalCenter: parent.verticalCenter
                }

                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    height: roomTextField.implicitHeight
                    spacing: 20

                    Accessible.id: "conference.login.room.header"
                    Accessible.role: Accessible.Grouping
                    Accessible.name: qsTr("Set room name")

                    Label {
                        text: qsTr("Room name:")
                        anchors.verticalCenter: parent.verticalCenter

                        Accessible.ignored: true
                    }

                    TextField {
                        id: roomTextField
                        width: 300
                        text: RandomRoomNameGenerator.randomJitsiRoomName()

                        Accessible.id: "conference.login.room.name"
                        Accessible.name: qsTr("Enter the room name")
                    }
                }

                Button {
                    id: authButton
                    text: qsTr("Authenticate")
                    anchors.horizontalCenter: parent.horizontalCenter
                    onClicked: () => {
                        authButton.enabled = false
                        control.startConference(roomTextField.text.trim(), "", IConferenceConnector.StartFlag.AudioActive)
                    }

                    Component.onCompleted: () => {
                        internal.authButton = authButton
                    }

                    Accessible.id: "conference.login.room.authenticate"
                }
            }
        }
    }


    Component {
        id: loggedInComponent

        Item {
            Column {
                spacing: 20
                anchors {
                    left: parent.left
                    right: parent.right
                    verticalCenter: parent.verticalCenter
                }

                // Label {
                //     anchors.horizontalCenter: parent.horizontalCenter
                //     text: `Join "${AuthManager.authenticatedJitsiRoom}"`
                // }


                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    height: roomTextField2.implicitHeight
                    spacing: 20

                    Accessible.id: "conference.room.header"
                    Accessible.role: Accessible.Grouping
                    Accessible.name: qsTr("Set room name")

                    Label {
                        text: qsTr("Room name:")
                        anchors.verticalCenter: parent.verticalCenter

                        Accessible.ignored: true
                    }

                    TextField {
                        id: roomTextField2
                        width: 300
                        // text: AuthManager.authenticatedJitsiRoom

                        Accessible.id: "conference.room.name"
                        Accessible.name: qsTr("Enter the room name")
                    }
                }

                Button {
                    id: joinRoomButton
                    text: 'Join Room'
                    anchors.horizontalCenter: parent.horizontalCenter

                    onClicked: () => control.startConference(roomTextField2.text.trim(), "", IConferenceConnector.StartFlag.AudioActive)

                    Accessible.id: "conference.room.join"
                }
            }
        }
    }

    Component {
        id: waitingForAuthComponent

        Item {
            Accessible.id: "conference.auth"
            Accessible.role: Accessible.StaticText
            Accessible.name: authMessage.text

            Label {
                id: authMessage
                anchors.centerIn: parent
                text: qsTr("Please authenticate in the opened browser window...")

                Accessible.ignored: true
            }
        }
    }

    Component {
        id: waitingForCameraAccessComponent

        Item {
            Accessible.id: "conference.cameraAccess"
            Accessible.role: Accessible.StaticText
            Accessible.name: cameraAccessMessage.text

            Label {
                id: cameraAccessMessage
                anchors.centerIn: parent
                text: qsTr("Please answer the system dialog about camera access permission...")

                Accessible.ignored: true
            }
        }
    }

    Component {
        id: jitsiViewComponent

        Item {
            id: jitsiViewItem

            property var pendingKnocks: []

            function enqueueKnock(id, name) {
                if (jitsiViewItem.pendingKnocks.some(e => e.id === id)) {
                    return
                }
                jitsiViewItem.pendingKnocks = [...jitsiViewItem.pendingKnocks, { id, name, }]

                if (ViewHelper.topDrawer.loader.sourceComponent !== knockedParticipantComponent) {
                    ViewHelper.topDrawer.loader.sourceComponent = knockedParticipantComponent
                }
            }

            function dequeueKnock(id) {
                const rest = jitsiViewItem.pendingKnocks.filter(e => e.id !== id)
                if (rest.length !== jitsiViewItem.pendingKnocks.length) {
                    jitsiViewItem.pendingKnocks = rest

                    if (rest.length === 0) {
                        ViewHelper.topDrawer.loader.sourceComponent = undefined
                    }
                }
            }

            readonly property Connections confConnConnections: Connections {
                target: confConn
                function onKnockAnswered(id : string) {
                    jitsiViewItem.dequeueKnock(id)
                }
            }

            Card {
                id: callMainCard
                anchors {
                    fill: callMainCard.parent

                    leftMargin: Theme.d * 2
                    bottomMargin: 15
                }

                ConferenceButtonBar {
                    id: topBar
                    height: topBar.implicitHeight
                    phase: control.phase
                    isOnHold: confConn.isOnHold
                    isMuted: confConn.isAudioMuted
                    isVideoMuted: confConn.isVideoMuted
                    isSharingScreen: confConn.isSharingScreen
                    isTileView: confConn.isTileView
                    isNativeVideoView: confConn.isNativeVideoEnabled
                    viewMode: (nativeVideoLoader.item as ConferenceVideoView)?.effectiveViewMode ?? viewSettings.viewMode
                    tileSortStrategy: viewSettings.tileSortStrategy
                    isHandRaised: confConn.isHandRaised
                    iConferenceConnector: confConn
                    anchors {
                        left: topBar.parent.left
                        right: topBar.parent.right
                        top: topBar.parent.top
                    }

                    onSetOnHold: () => confConn.toggleHold()
                    onSetAudioMuted: (value) => GlobalMuteState.toggleMute()
                    onSetVideoMuted: (value) => confConn.setVideoMuted(value)
                    onSetScreenShare: (value, screen) => {
                        internal.shareFullScreen = screen
                        confConn.setSharingScreen(value)
                    }
                    onSetTileView: (value) => confConn.setTileView(value)
                    onSetViewMode: mode => {
                                       viewSettings.viewMode = mode

                                       const videoView = nativeVideoLoader.item as ConferenceVideoView
                                       if (videoView) {
                                           videoView.isStageForced = false
                                       }
                                   }
                    onSetTileSortStrategy: strategy => viewSettings.tileSortStrategy = strategy
                    onSetRaiseHand: (value) => confConn.setHandRaised(value)

                    onShowVirtualBackgroundDialog: () => confConn.showVirtualBackgroundDialog()
                    onOpenSetPasswordDialog: () => ViewHelper.topDrawer.loader.sourceComponent = setPasswordItemComponent
                    onOpenVideoQualityDialog: () => ViewHelper.topDrawer.loader.sourceComponent = videoQualityComponent
                    onOpenDialInInfoDialog: (numbers, code) => {
                        ViewHelper.topDrawer.loader.sourceComponent = dialInInfoComponent
                        ViewHelper.topDrawer.loader.item.numbers = numbers
                        ViewHelper.topDrawer.loader.item.code = code
                    }
                    onOpenKnockedParticipantDialog: (id, name) => jitsiViewItem.enqueueKnock(id, name)

                    onHangup: () => internal.leave()
                    onFinishForAll: () => confConn.terminateConference()
                }

                Loader {
                    id: jitsiViewLoader
                    active: internal.isWebViewLoaded
                    anchors {
                        top: topBar.bottom
                        bottom: parent.bottom
                        left: parent.left
                        right: parent.right
                    }

                    sourceComponent: WebEngineView {
                        id: jitsiView
                        // Web view must be kept for native video, but invisible
                        opacity: confConn.isNativeVideoEnabled ? 0 : 1
                        enabled: !confConn.isNativeVideoEnabled
                        settings {
                            localStorageEnabled: true
                            screenCaptureEnabled: true
                            playbackRequiresUserGesture: false  // lib-jitis-meet page: remote audio starts automatically
                        }
                        profile: CertificateProfile.profile
                        webChannel: WebChannel {
                            registeredObjects: [ confConn ]
                        }

                        Component.onCompleted:
                            () => {
                                const script = WebEngine.script()
                                script.name = "gonnectCamera"
                                script.sourceUrl = "qrc:/webengine/gonnectCamera.js"
                                script.injectionPoint = WebEngineScript.DocumentCreation
                                script.worldId = WebEngineScript.MainWorld
                                script.runsOnSubFrames = true
                                jitsiView.userScripts.insert(script)

                                const remoteVideoSource = confConn.remoteVideoScriptInternal()
                                if (remoteVideoSource !== "") {
                                    const remoteVideoScript = WebEngine.script()
                                    remoteVideoScript.name = "gonnectRemoteVideo"
                                    remoteVideoScript.sourceCode = remoteVideoSource
                                    remoteVideoScript.injectionPoint = WebEngineScript.DocumentCreation
                                    remoteVideoScript.worldId = WebEngineScript.MainWorld
                                    remoteVideoScript.runsOnSubFrames = true
                                    jitsiView.userScripts.insert(remoteVideoScript)
                                }

                                jitsiView.loadJitsiSite()
                            }

                        onJavaScriptConsoleMessage: (level, message, line, source) => {
                            // Prevent writing JWT to log
                            const sourceWithoutQuery = source.split("?")[0]
                            if (level >= 2) {
                                console.error(category, message + ": " + sourceWithoutQuery + " +" + line)
                            } else if (level === 1) {
                                console.warn(category, message + ": " + sourceWithoutQuery + " +" + line)
                            } else {
                                console.log(category, message + ": " + sourceWithoutQuery + " +" + line)
                            }
                        }

                        onPermissionRequested: (permission) => {
                            console.debug(category, "Permission requested:", permission.permissionType)

                            const isCameraRequest = permission.permissionType === WebEnginePermission.PermissionType.MediaVideoCapture
                                                 || permission.permissionType === WebEnginePermission.PermissionType.MediaAudioVideoCapture

                            if (isCameraRequest) {
                                // Camera frames received from GOnnect - browser must never open camera
                                console.warn(category, "Denying camera permission request in WebEngine")
                                permission.deny()
                            } else {
                                permission.grant()
                            }
                        }

                        onSelectClientCertificate: selection => {
                                                       console.log("WebViewWidget client certificate requested, have", selection.certificates.length)

                                                       if (selection.certificates.length > 0) {
                                                           selection.select(selection.certificates[0])
                                                       }
                                                   }

                        onLoadingChanged: (info) => {
                            if (info.status === WebEngineView.LoadSucceededStatus) {
                                if (!confConn.isLibJitsiMeetEnabled) {
                                    jitsiView.runJavaScript(confConn.jitsiJavascriptInternal())
                                }
                            } else if (info.status === WebEngineView.LoadFailedStatus) {
                                console.error(category, `failed to load HTML: ${info.errorString} (domain: ${info.errorDomain}, code: ${info.errorCode})`)
                            }
                        }

                        function loadJitsiSite() {
                            if (CertHelper.clientCertsInitialized) {
                                const html = confConn.isLibJitsiMeetEnabled
                                             ? confConn.sessionHtmlInternal()
                                             : confConn.jitsiHtmlInternal()
                                jitsiView.loadHtml(html, GlobalInfo.jitsiUrl())
                            }
                        }

                        Connections {
                            target: CertHelper
                            function onClientCertsInitializedChanged() {
                                jitsiView.loadJitsiSite()
                            }
                        }

                        Connections {
                            target: jitsiView
                            enabled: GlobalInfo.useNewScreenSharingAPI()

                            function onDesktopMediaRequested(request) {
                                if (Qt.platform.os === "linux") {
                                    internal.selectFirstDesktopSource(request, internal.shareFullScreen)
                                } else {
                                    ViewHelper.topDrawer.loader.sourceComponent = desktopMediaSelectionComponent
                                    ViewHelper.topDrawer.loader.item.isScreenSelection = internal.shareFullScreen
                                    ViewHelper.topDrawer.loader.item.request = request
                                }
                            }
                        }

                        Connections {
                            target: confConn
                            function onIsPasswordRequiredChanged() {
                                if (confConn.isPasswordRequired) {
                                    ViewHelper.topDrawer.loader.sourceComponent = passwordItemComponent
                                } else {
                                    ViewHelper.topDrawer.loader.sourceComponent = undefined
                                }
                            }
                        }
                    }
                }

                Loader {
                    id: nativeVideoLoader
                    active: confConn.isNativeVideoEnabled && !lobbyLoader.active
                    anchors {
                        top: topBar.bottom
                        bottom: parent.bottom
                        left: parent.left
                        right: parent.right
                        margins: Theme.d
                    }

                    sourceComponent: ConferenceVideoView {
                        conferenceConnector: confConn
                        viewMode: viewSettings.viewMode
                        sortStrategy: viewSettings.tileSortStrategy
                        onSetViewMode: mode => viewSettings.viewMode = mode
                    }
                }

                Loader {
                    id: lobbyLoader
                    active: internal.showLobbyScreen
                    anchors {
                        top: topBar.bottom
                        bottom: parent.bottom
                        left: parent.left
                        right: parent.right
                        margins: Theme.d
                    }

                    sourceComponent: Prejoin {
                        isWaitingInLobby: control.phase === ConferencePhase.WaitingInLobby
                        isVideoActive: internal.isPreparing
                                       && (internal.pendingStart.startFlags & IConferenceConnector.StartFlag.VideoActive) !== 0
                        isAudioActive: internal.isPreparing
                                       && (internal.pendingStart.startFlags & IConferenceConnector.StartFlag.AudioActive) !== 0
                        onJoinRequested: (isVideoActive, isAudioActive) => internal.joinPending(isVideoActive, isAudioActive)
                    }
                }

                // TODO: correct design
                Label {
                    id: connectionInterruptedHint
                    visible: confConn.isConnectionInterrupted && control.phase === ConferencePhase.InConference
                    text: qsTr("Connection interrupted, trying to restore...")
                    anchors {
                        top: nativeVideoLoader.top
                        horizontalCenter: nativeVideoLoader.horizontalCenter
                        topMargin: Theme.d * 2
                    }

                    Accessible.id: "conference.connection.interrupted"
                    Accessible.role: Accessible.StaticText
                    Accessible.name: connectionInterruptedHint.text
                }

                Component {
                    id: passwordItemComponent

                    Item {
                        id: passwordItem
                        implicitWidth: 360
                        implicitHeight: passwordItemColumn.implicitHeight

                        function respondPassword() {
                            confConn.enterPassword(passwordField.text, rememberCheckBox.checked)
                        }

                        function cancel() {
                            confConn.leaveConference()
                            ViewHelper.topDrawer.loader.sourceComponent = undefined
                        }

                        Column {
                            id: passwordItemColumn
                            topPadding: 20
                            spacing: 20
                            anchors {
                                left: parent.left
                                right: parent.right
                                verticalCenter: parent.verticalCenter
                            }

                            Accessible.id: "conference.room.password.header"
                            Accessible.role: Accessible.Grouping
                            Accessible.name: passwordRequired.text

                            Label {
                                id: passwordRequired
                                text: qsTr("This conference is protected by a password. Please enter it to join the room.")
                                wrapMode: Text.Wrap
                                anchors {
                                    left: parent.left
                                    right: parent.right
                                }

                                Accessible.ignored: true
                            }

                            TextField {
                                id: passwordField
                                echoMode: TextInput.Password
                                placeholderText: qsTr("Password")
                                anchors {
                                    left: parent.left
                                    right: parent.right
                                }

                                Keys.onEnterPressed: () => passwordItem.respondPassword()
                                Keys.onReturnPressed: () => passwordItem.respondPassword()
                                Keys.onEscapePressed: () => passwordItem.cancel()
                                Component.onCompleted: () => passwordField.forceActiveFocus()

                                Accessible.id: "conference.room.password"
                                Accessible.name: qsTr("Enter the password")
                            }

                            CheckBox {
                                id: rememberCheckBox
                                text: qsTr("Remember password")
                                anchors {
                                    left: parent.left
                                    right: parent.right
                                }

                                Accessible.id: "conference.room.password.save"
                            }

                            Row {
                                anchors.horizontalCenter: parent.horizontalCenter
                                spacing: 20

                                Button {
                                    id: cancelButton
                                    text: qsTr("Cancel")

                                    onClicked: () => passwordItem.cancel()

                                    Accessible.id: "conference.room.password.cancel"
                                }

                                Button {
                                    id: joinRoomButton
                                    text: qsTr("Join Room")
                                    enabled: passwordField.text.length > 0
                                    highlighted: true

                                    onClicked: () => passwordItem.respondPassword()

                                    Accessible.id: "conference.room.password.join"
                                }
                            }
                        }
                    }
                }

                Component {
                    id: dialInInfoComponent

                    DialInInfo {}
                }

                Component {
                    id: desktopMediaSelectionComponent

                    DesktopMediaSelection {}
                }

                Component {
                    id: knockedParticipantComponent

                    KnockedParticipant {
                        id: knockedParticipantDialog
                        knockModel: jitsiViewItem.pendingKnocks
                        onAccepted: id => confConn.answerKnockingParticipant(id, true)
                        onRejected: id => confConn.answerKnockingParticipant(id, false)
                    }
                }

                Component {
                    id: setPasswordItemComponent

                    Item {
                        id: setPasswordItem
                        implicitWidth: 360
                        implicitHeight: setPasswordItemColumn.implicitHeight

                        function setPassword(password : string) {
                            confConn.setRoomPassword(password)
                            ViewHelper.topDrawer.loader.sourceComponent = undefined
                        }

                        function cancel() {
                            ViewHelper.topDrawer.loader.sourceComponent = undefined
                        }

                        Column {
                            id: setPasswordItemColumn
                            topPadding: 20
                            spacing: 20
                            anchors {
                                left: parent.left
                                right: parent.right
                                verticalCenter: parent.verticalCenter
                            }

                            Accessible.id: "conference.room.password.required"
                            Accessible.role: Accessible.Grouping
                            Accessible.name: qsTr("Password required")

                            states: [
                                State {
                                    name: "PASSWORD_SET_BY_ME"
                                    when: confConn.isRoomLocked && confConn.roomPassword !== ""

                                    PropertyChanges {
                                        passwordField.visible: false
                                        passwordLabel.visible: true
                                        copyClipboardButton.text: confConn.roomPassword
                                        newPasswordLabel.visible: false
                                        existingPasswordLabel.visible: true
                                        removePasswordButton.visible: true
                                        savePasswordButton.visible: false
                                    }
                                },
                                State {
                                    name: "PASSWORD_SET_BY_SOMEONE_ELSE"
                                    when: confConn.isRoomLocked && confConn.roomPassword === ""

                                    PropertyChanges {
                                        passwordField.visible: false
                                        otherSetPasswordLabel.visible: true
                                        copyClipboardButton.visible: false
                                        newPasswordLabel.visible: false
                                        showPasswordSwitch.visible: false
                                        savePasswordButton.visible: false
                                    }
                                }
                            ]

                            Label {
                                id: newPasswordLabel
                                text: qsTr("Enter a password to protect this conference room. Other users must enter it before taking part in the session.")
                                wrapMode: Text.Wrap
                                anchors {
                                    left: parent.left
                                    right: parent.right
                                }

                                Accessible.id: "conference.room.password-required.header"
                            }

                            Label {
                                id: existingPasswordLabel
                                visible: false
                                text: qsTr("This password has been set for the conference room and must be entered by users before taking part in the session.")
                                wrapMode: Text.Wrap
                                anchors {
                                    left: parent.left
                                    right: parent.right
                                }

                                Accessible.id: "conference.room.existing-password"
                            }

                            Label {
                                id: otherSetPasswordLabel
                                visible: false
                                text: qsTr("The room password has been set by someone else.")
                                wrapMode: Text.Wrap
                                anchors {
                                    left: parent.left
                                    right: parent.right
                                }

                                Accessible.id: "conference.room.password.hint"
                            }

                            Item {
                                height: passwordField.implicitHeight
                                anchors {
                                    left: parent.left
                                    right: parent.right
                                }

                                TextField {
                                    id: passwordField
                                    echoMode: showPasswordSwitch.checked ? TextInput.Normal : TextInput.Password
                                    placeholderText: qsTr("Password")
                                    anchors {
                                        left: parent.left
                                        right: copyClipboardButton.left
                                        rightMargin: 10
                                    }

                                    Component.onCompleted: () => passwordField.forceActiveFocus()

                                    Accessible.id: "conference.password"
                                    Accessible.name: qsTr("Enter the password")
                                }

                                Label {
                                    id: passwordLabel
                                    text: showPasswordSwitch.checked ? confConn.roomPassword : "*".repeat(confConn.roomPassword.length)
                                    visible: false
                                    font {
                                        family: "Mono"
                                        weight: Font.Medium
                                    }
                                    anchors {
                                        left: parent.left
                                        right: copyClipboardButton.left
                                        rightMargin: 10
                                        verticalCenter: parent.verticalCenter
                                    }

                                    Accessible.ignored: true
                                }

                                ClipboardButton {
                                    id: copyClipboardButton
                                    text: passwordField.text
                                    anchors {
                                        verticalCenter: parent.verticalCenter
                                        right: parent.right
                                    }
                                }
                            }

                            Switch {
                                id: showPasswordSwitch
                                text: qsTr("Show password")
                                anchors {
                                    left: parent.left
                                    right: parent.right
                                }

                                Accessible.id: "conference.password.show"
                            }

                            Row {
                                anchors.horizontalCenter: parent.horizontalCenter
                                spacing: 20

                                Button {
                                    id: cancelButton
                                    text: qsTr("Cancel")

                                    onClicked: () => setPasswordItem.cancel()

                                    Accessible.id: "conference.password.cancel"
                                }

                                Button {
                                    id: removePasswordButton
                                    visible: false
                                    text: qsTr("Remove")
                                    onClicked: () => setPasswordItem.setPassword("")

                                    Accessible.id: "conference.password.remove"
                                }

                                Button {
                                    id: savePasswordButton
                                    text: qsTr("Save")
                                    enabled: passwordField.text.length > 0
                                    highlighted: true

                                    onClicked: () => setPasswordItem.setPassword(passwordField.text)

                                    Accessible.id: "conference.password.save"
                                }
                            }
                        }
                    }
                }

                Component {
                    id: videoQualityComponent

                    Item {
                        implicitWidth: 360
                        implicitHeight: videoQualityColumn.implicitHeight

                        Column {
                            id: videoQualityColumn
                            topPadding: 20
                            spacing: 5
                            anchors {
                                left: parent.left
                                right: parent.right
                                verticalCenter: parent.verticalCenter
                            }

                            Accessible.role: Accessible.Grouping
                            Accessible.name: qsTr("Video quality")

                            component QualityButton : RadioButton {
                                id: qButton
                                checked: confConn.videoQuality === qButton.qualityValue
                                anchors {
                                    left: parent?.left
                                    right: parent?.right
                                }

                                required property int qualityValue

                                onToggled: () => confConn.setVideoQuality(qButton.qualityValue)

                                Accessible.id: "conference.video.quality"
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: qButton.text
                                Accessible.description: qsTr("Change the video quality of this meeting")
                                Accessible.focusable: true
                                Accessible.onPressAction: () => confConn.setVideoQuality(qButton.qualityValue)
                            }

                            QualityButton {
                                text: qsTr("No video (audio only)")
                                qualityValue: IConferenceConnector.VideoQuality.AudioOnly
                            }

                            QualityButton {
                                text: qsTr("Lowest quality")
                                qualityValue: IConferenceConnector.VideoQuality.Low
                            }

                            QualityButton {
                                text: qsTr("Standard quality")
                                qualityValue: IConferenceConnector.VideoQuality.Average
                            }

                            QualityButton {
                                text: qsTr("Highest quality")
                                qualityValue: IConferenceConnector.VideoQuality.Maximum
                            }

                            Button {
                                id: closeButton
                                text: qsTr("Close")
                                highlighted: true
                                anchors.right: parent.right

                                onClicked: () => ViewHelper.topDrawer.loader.sourceComponent = undefined

                                Accessible.id: "conference.video.close"
                            }
                        }
                    }
                }
            }
        }
    }

    Item {
        id: verticalDragbarDummy
        width: 24
        visible: callListCard.visible
        anchors {
            top: parent.top
            bottom: parent.bottom
            right: callListCard.left
        }

        Accessible.id: "conference.dragbar"
        Accessible.role: Accessible.Border
        Accessible.name: qsTr("Drag bar")

        HoverHandler {
            id: verticalDragbarDummyHoverHandler
            enabled: false
            cursorShape: Qt.SplitHCursor
        }

        DragHandler {
            id: verticalDragbarDummyDragHandler
            enabled: false
            yAxis.enabled: false
            xAxis {
                minimum: control.LayoutMirroring.enabled ? (1/5 * control.width) : (1/2 * control.width)
                maximum: control.LayoutMirroring.enabled ? (1/2 * control.width) : (control.width - callSideBar.optimalExtendedWidth - verticalDragbarDummy.width - callListCard.anchors.rightMargin)
            }

            onActiveChanged: () => {
                // Make sure all widths update correctly again as dragging breaks the x binding
                if (!verticalDragbarDummyDragHandler.active) {
                    const factor = verticalDragbarDummy.x / control.width
                    verticalDragbarDummy.x = Qt.binding(() => factor * control.width)
                }
            }
        }
    }

    Card {
        id: callListCard
        width: 70
        visible: confConn.isInConference
        anchors {
            top: parent.top
            right: parent.right
            bottom: parent.bottom

            rightMargin: Theme.d * 2
            bottomMargin: 15
        }

        CallSideBar {
            id: callSideBar
            anchors.fill: parent
            conferenceMode: true
            chatAvailable: confConn.hasCapability(IConferenceConnector.Capability.ChatInCall)
                           || upgradeRoomsAggregator.chatRooms.length > 0
                           || callSideBar.linkedRoomsCount > 0
            personsAvailable: confConn.hasCapability(IConferenceConnector.Capability.UserRoles)
            conferenceConnector: confConn
            roomsAggregator: AggregatedDirectRoomsOfContact {
                id: upgradeRoomsAggregator
                onBestMatchingChatRoomChanged: () => callSideBar.maybeAutoOpenChat()
            }

            function maybeAutoOpenChat() {
                if (internal.chatAutoOpened || !confConn.isInConference) {
                    return
                }

                if (upgradeRoomsAggregator.bestMatchingChatRoom && !callSideBar.conferenceChatInUse) {
                    internal.chatAutoOpened = true
                    callSideBar.selectedSideBarMode = CallSideBar.Chat
                }
            }

            Connections {
                target: confConn
                function onIsInConferenceChanged() {
                    if (confConn.isInConference) {
                        callSideBar.maybeAutoOpenChat()
                    } else {
                        internal.chatAutoOpened = false
                        callSideBar.selectedSideBarMode = CallSideBar.None
                    }
                }

                function onNumberOfUsersChanged() {
                    callSideBar.maybeAutoOpenChat()
                }
            }

            Connections {
                target: ViewHelper
                function onShowConferenceChat() {
                    if (callSideBar.chatAvailable) {
                        callSideBar.selectedSideBarMode = CallSideBar.Chat
                    }
                }
            }
        }
    }
}
