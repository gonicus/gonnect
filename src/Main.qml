pragma ComponentBehavior: Bound

import QtQuick
import QtCore
import base

Item {
    id: baseItem

    Settings {
        id: settings
        location: ViewHelper.userConfigPath
        category: "generic"

        property bool showMainWindowOnStart: true
        property bool showTrayDialog: true
    }

    Component.onCompleted: () => {
        qsTr("QT_LAYOUT_DIRECTION", "QGuiApplication");

        DialogFactory.rootItem = baseItem

        if (settings.showMainWindowOnStart) {
            gonnectWindow.show()
        }

        if (!ViewHelper.isSystrayAvailable() && settings.showTrayDialog) {
            const item = DialogFactory.createInfoDialog({
                                                            title: qsTr("No system tray available"),
                                                            text: qsTr("GOnnect provides quick access to functionality by providing a system tray. Your desktop environment does not provide one.")
                                                        })
            item.accepted.connect(() => settings.showTrayDialog = false)
        }

        if (SentryController.hasPendingCrashReport) {
            const crashIntroDialog = DialogFactory.createConfirmDialog({
                title: qsTr("GOnnect has crashed"),
                text: qsTr("GOnnect has detected a crash on its last run. Do you want to help fixing the issue by providing information? Then please continue, check the collected data and send them to the developers.\n\nOtherwise, press ignore and GOnnect will not ask you again when a crash occurs."),
                acceptText: qsTr("Continue"),
                rejectText: qsTr("Ignore")
            })
            crashIntroDialog.accepted.connect(() => crashReportWindowComponent.createObject(baseItem).show())
            crashIntroDialog.rejected.connect(() => SentryController.disableCrashReporting())
        }

        if (ViewHelper.unsupportedPlatform) {
            DialogFactory.createInfoDialog({
                        title: qsTr("Information"),
                        text: qsTr("GOnnect is under testing for your operating system and is not yet officially released. There is no feature parity with the Linux version yet, and there may be bugs that we didn't find yet. You're welcome with reporting these issues on github. Happy testing!")
                    })
        }
    }

    Component {
        id: crashReportWindowComponent
        CrashReportWindow {}
    }

    Connections {
        id: viewHelperConnections
        target: ViewHelper

        property EmergencyCallIncomingWindow emergencyWindow: null
        property var passwordDialogs: ({})
        property var oauthLoginDialogs: ({})

        function onActivateSearch() {
            gonnectWindow.ensureVisible()
            Qt.callLater(() => gonnectWindow.focusSearchBox())  // ensureVisible can be async
        }
        function onShowSettings() {
            gonnectWindow.showPage(SelectionState.settingsPageId(),
                                             MainPageSelection.PageType.Settings)
            gonnectWindow.ensureVisible()
        }
        function onShowShortcuts() { shortcutsWindowComponent.createObject(baseItem).show() }
        function onShowAbout() { aboutWindowComponent.createObject(baseItem).show() }
        function onShowQuitConfirm() {
            const item = DialogFactory.createConfirmDialog({ text: qsTr("There are still phone calls going on, do you really want to quit?") })
            item.accepted.connect(() => ViewHelper.quitApplicationNoConfirm())
        }
        function onShowEmergency(accountId : string, callId : int, displayName : string) {
            const item = emergencyWindowComponent.createObject(baseItem, { accountId, callId, displayName })
            item.show()
            item.raise()
            viewHelperConnections.emergencyWindow = item
        }
        function onHideEmergency() {
            if (viewHelperConnections.emergencyWindow) {
                viewHelperConnections.emergencyWindow.hide()
                viewHelperConnections.emergencyWindow = null
            }
        }

        function onOpenMeetingRequested(meetingId : string, displayName : string, startFlags : int, callHistoryItem : variant, contact : variant) {
            gonnectWindow.ensureVisible()

            Qt.callLater(() => {
                gonnectWindow.openMeeting(meetingId, displayName, startFlags, callHistoryItem, contact)
            })
        }

        function onPasswordRequested(id : string, host : string) {
            const existingDialogs = viewHelperConnections.passwordDialogs

            if (!existingDialogs[id]) {
                const dialog = DialogFactory.createDialog("CredentialsDialog.qml", { text: qsTr("Please enter the password for %1:").arg(host) })
                dialog.onPasswordAccepted.connect(pw => ViewHelper.respondPassword(id, pw))

                viewHelperConnections.passwordDialogs[id] = dialog
                dialog.Component.destruction.connect(() => delete viewHelperConnections.passwordDialogs[id])
            } else {
                existingDialogs[id].show()
                existingDialogs[id].raise()
            }
        }

        function onOauthLoginRequested(id : string, reason : string) {
            const existingDialogs = viewHelperConnections.oauthLoginDialogs

            if (!existingDialogs[id]) {
                const dialog = DialogFactory.createDialog("OauthLoginDialog.qml", { text: reason })
                dialog.onStartOauthLogin.connect(() => ViewHelper.respondStartOauthLogin(id))
                dialog.onCloseDialog.connect(() => ViewHelper.respondOauthLoginClosed(id))

                viewHelperConnections.oauthLoginDialogs[id] = dialog
                dialog.Component.destruction.connect(() => delete viewHelperConnections.oauthLoginDialogs[id])
            } else {
                existingDialogs[id].show()
                existingDialogs[id].raise()
            }
        }

        function onOauthLoginStatus(id : string, status : string, canRetry : bool) {
            const dialog = viewHelperConnections.oauthLoginDialogs[id]
            if (dialog) {
                dialog.setStatus(status, canRetry)
                dialog.show()
                dialog.raise()
            }
        }

        function onRecoveryKeyRequested(id : string, displayName : string) {
            const dialog = DialogFactory.createDialog("CredentialsDialog.qml", { text: qsTr("Please enter the recovery key for %1:").arg(displayName) })
            dialog.onPasswordAccepted.connect(key => ViewHelper.respondRecoveryKey(id, key))
        }
    }

    GonnectWindow {
        id: gonnectWindow

        onClosing: closeEvent => {
            closeEvent.accepted = false

            if (GlobalCallState.globalCallState & (ICallState.State.CallActive
                | ICallState.State.RingingIncoming
                | ICallState.State.RingingOutgoing)) {
                const item = DialogFactory.createConfirmDialog({
                    title: qsTr("End all calls"),
                                                               text: qsTr("Do you really want to close this window and terminate all ongoing calls?")
                })
                item.accepted.connect(() => {
                    SIPCallManager.endAllCalls()
                    gonnectWindow.hide()
                })
                } else {
                    gonnectWindow.hide()
                }
        }
    }

    Connections {
        id: sipAccountManagerConnections
        target: SIPAccountManager
        ignoreUnknownSignals: true
        function onAuthorizationFailed(accountId : string) {
            const dialog = DialogFactory.createDialog("CredentialsDialog.qml", { text: qsTr("Please enter the password for the SIP account:") })
            dialog.onPasswordAccepted.connect(pw => SIPAccountManager.setAccountCredentials(accountId, pw))
        }
        function onConnectionError(code : int, message : string) {
            DialogFactory.createInfoDialog({
                title: qsTr("SIP Registration failed"),
                text: qsTr("SIP registration failed with status %1: %2").arg(code).arg(message)
            })
        }
    }

    Component {
        id: shortcutsWindowComponent
        ShortcutsWindow {}
    }

    Component {
        id: aboutWindowComponent
        AboutWindow {}
    }

    Component {
        id: emergencyWindowComponent
        EmergencyCallIncomingWindow {}
    }

    Component {
        id: sipTemplateWizardComponent
        SipTemplateWizard {}
    }

    Connections {
        target: GlobalCallState

        function onGlobalCallStateChanged() {
            if (GlobalCallState.globalCallState & (ICallState.State.CallActive | ICallState.State.RingingIncoming)) {
                gonnectWindow.ensureVisible()
            }
        }
    }

    Connections {
        target: SIPManager

        function onNotConfigured() {
            const item = sipTemplateWizardComponent.createObject(baseItem)
            item.show()
        }
    }

    AudioEnvWindow {
        id: configureUnknownAudioEnvWindow

        readonly property Connections audioManagerConnections: Connections {
            target: AudioManager
            function onNoMatchingAudioProfile() {
                configureUnknownAudioEnvWindow.show()
            }

            function onMatchingAudioProfile() {
                configureUnknownAudioEnvWindow.close()
            }
        }
    }

    Connections {
        target: ErrorBus
        function onError(msg : string) {
            DialogFactory.createInfoDialog({
                title: qsTr("Error"),
                text: msg
            })
        }
        function onFatalError(msg : string) {
            const item = DialogFactory.createInfoDialog({
                title: qsTr("Fatal Error"),
                text: msg
            })
            item.accepted.connect(() => Qt.quit())
        }
    }

}
