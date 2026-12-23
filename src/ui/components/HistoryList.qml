pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Material
import QtQuick.Controls.impl
import QtQuick.Layouts
import base

Item {
    id: control

    property alias limit: historyModel.limit
    property int listMargin: 20

    readonly property alias count: list.count
    readonly property bool hasPastCalls: list.count > 0
    readonly property HistoryProxyModel proxyModel: list.model

    Label {
        anchors.centerIn: parent
        visible: !control.hasPastCalls
        color: Theme.secondaryTextColor
        font.pixelSize: Theme.fontSizeLarge
        text: "🕓  " + qsTr("No past calls")

        Accessible.name: qsTr("No past calls")
    }

    ListView {
        id: list
        clip: true
        topMargin: 20
        visible: control.hasPastCalls
        anchors.fill: parent

        Accessible.role: Accessible.List
        Accessible.name: qsTr("History")
        Accessible.description: qsTr("Searchable list of past calls and meetings")

        ScrollBar.vertical: ScrollBar {
            id: verticalScrollBar
            width: 10
            clip: true
        }

        model: HistoryProxyModel {
            id: historyProxyModel

            HistoryModel {
                id: historyModel
            }
        }

        section.property: "day"
        section.delegate: Rectangle {
            id: sectionDelg
            radius: 4
            height: 25
            color: Theme.backgroundOffsetColor
            anchors {
                left: parent?.left
                right: parent?.right

                leftMargin: control.listMargin
                rightMargin: control.listMargin
            }

            required property date section

            Label {
                id: sectionLabel
                text: sectionDelg.section.toLocaleDateString(Qt.locale(), "dddd, dd. MMMM yyyy")
                anchors.centerIn: parent
            }

            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("History item section")
            Accessible.description: qsTr("Header for the currently selected day: %1").arg(sectionLabel.text)
        }

        delegate: Item {
            id: delg
            enabled: ViewHelper.isJitsiAvailable || !delg.isJitsiMeetCall
            height: Math.max(50, rowLayout.implicitHeight + Theme.d)
            anchors {
                left: parent?.left
                right: parent?.right

                leftMargin: control.listMargin
                rightMargin: control.listMargin
            }

            required property int id
            required property string contactId
            required property date time
            required property string contactName
            required property string company
            required property string location
            required property string account
            required property string remoteUrl
            required property string remotePhoneNumber
            required property int durationSeconds
            required property int type
            required property bool isBlocked
            required property bool isAnonymous
            required property bool isFavorite
            required property bool wasEstablished
            required property bool isMissed
            required property bool hasBuddyState
            required property bool hasAvatar
            required property string avatarPath
            required property list<string> hops

            property int buddyStatus: SIPBuddyState.UNKNOWN
            readonly property bool isReady: delg.buddyStatus === SIPBuddyState.READY

            readonly property bool isJitsiMeetCall: delg.type & CallHistoryItem.Type.JitsiMeetCall
            readonly property bool isSIPCall: delg.type & CallHistoryItem.Type.SIPCall

            function updateBuddyStatus() {
                delg.buddyStatus = delg.hasBuddyState ? SIPManager.buddyStatus(delg.remoteUrl) : SIPBuddyState.UNKNOWN
            }

            Component.onCompleted: () => {
                                       delg.updateBuddyStatus()
                                       aggregatedRooms.updateContactId()
                                   }
            onContactIdChanged: () => aggregatedRooms.updateContactId()
            onRemoteUrlChanged: () => delg.updateBuddyStatus()
            onHasBuddyStateChanged: () => delg.updateBuddyStatus()

            Accessible.role: Accessible.ListItem
            Accessible.name: qsTr("%1, %2, %3").arg(delg.contactName).arg(delg.remotePhoneNumber).arg(timeTextLabel.text)
            Accessible.description: qsTr("Company %1, location %2, duration %3").arg(delg.company ?? "-").arg(delg.location ?? "-").arg(durationTextLabel.text)

            Connections {
                target: SIPManager
                enabled: delg.hasBuddyState
                function onBuddyStateChanged(url : string, status : int) {
                    delg.updateBuddyStatus()
                }
            }

            AggregatedDirectRoomsOfContact {
                id: aggregatedRooms

                function updateContactId() {
                    aggregatedRooms.setContactById(delg.contactId)
                }
            }

            Rectangle {
                id: rowBackground
                anchors.fill: parent
                radius: 4
                color: rowHoverHandler.hovered ? Theme.backgroundOffsetHoveredColor : 'transparent'
            }

            RowLayout {
                id: rowLayout
                height: rowLayout.implicitHeight
                spacing: 0
                anchors {
                    left: parent.left
                    right: parent.right
                    verticalCenter: parent.verticalCenter
                }

                AvatarImage {
                    id: avatarImage
                    initials: ViewHelper.initials(delg.contactName)
                    source: delg.hasAvatar ? delg.avatarPath : ""
                    visible: delg.hasAvatar || delg.name !== ""
                    showPresenceStatus: delg.hasBuddyState || delg.isBlocked
                    presenceStatus: delg.buddyStatus
                    isBlocked: delg.isBlocked
                    size: 40
                    indicatorComponent: Component { BuddyStatusIndicator {} }

                    Layout.preferredWidth: 40
                    Layout.preferredHeight: 40
                    Layout.leftMargin: 10
                    Layout.rightMargin: 10
                    Layout.alignment: Qt.AlignVCenter
                }

                Item {
                    id: nameCompanyContainer
                    Layout.preferredWidth: (delg.width - avatarImage.width - typeIcon.width - timesContainer.width - 50) / 2
                    Layout.alignment: Qt.AlignVCenter
                    implicitHeight: contactNameLabel.implicitHeight + (companyLabel.visible ? companyLabel.implicitHeight : 0)
                    implicitWidth: Math.max(contactNameLabel.implicitWidth, companyLabel.implicitWidth)

                    Label {
                        id: contactNameLabel
                        text: delg.contactName
                        font.weight: Font.Medium
                        elide: Label.ElideRight
                        color: !delg.enabled
                               ? Theme.secondaryTextColor
                               : (delg.isMissed ? Theme.redColor : Theme.primaryTextColor)
                        anchors {
                            left: parent.left
                            right: parent.right
                            verticalCenter: parent.verticalCenter
                        }
                        states: [
                            State {
                                when: companyLabel.visible
                                AnchorChanges {
                                    target: contactNameLabel
                                    anchors {
                                        verticalCenter: undefined
                                        bottom: contactNameLabel.parent?.verticalCenter
                                    }
                                }
                            }
                        ]

                        Accessible.ignored: true
                    }

                    Label {
                        id: companyLabel
                        text: delg.company
                        visible: !!companyLabel.text
                        color: Theme.secondaryTextColor
                        elide: Label.ElideRight
                        anchors {
                            top: parent.verticalCenter
                            left: parent.left
                            right: parent.right
                        }

                        Accessible.ignored: true
                    }
                }

                Item {
                    id: phoneNumberLocationContainer
                    Layout.preferredWidth: nameCompanyContainer.Layout.preferredWidth
                    Layout.alignment: Qt.AlignVCenter
                    implicitHeight: phoneNumberLabel.implicitHeight + (locationLabel.visible ? locationLabel.implicitHeight : 0)
                    implicitWidth: Math.max(phoneNumberLabel.implicitWidth, locationLabel.implicitWidth)

                    Label {
                        id: phoneNumberLabel
                        elide: Label.ElideRight
                        text: delg.remotePhoneNumber + (delg.hops.length > 0
                                                        ? qsTr(", via %1").arg(delg.hops.join(" → "))
                                                        : "")
                        anchors {
                            left: parent.left
                            right: parent.right
                            bottom: parent.verticalCenter
                        }

                        states: [
                            State {
                                when: !locationLabel.visible
                                AnchorChanges {
                                    target: phoneNumberLabel
                                    anchors {
                                        bottom: undefined
                                        verticalCenter: phoneNumberLocationContainer.verticalCenter
                                    }
                                }
                            }
                        ]

                        Accessible.ignored: true
                    }

                    Label {
                        id: locationLabel
                        visible: locationLabel.text !== ""
                        color: Theme.secondaryTextColor
                        elide: Label.ElideRight
                        text: delg.location
                        anchors {
                            top: parent.verticalCenter
                            left: parent.left
                            right: parent.right
                        }

                        Accessible.ignored: true
                    }
                }

                Item {
                    id: typeIcon
                    Layout.preferredWidth: 20
                    Layout.preferredHeight: 20
                    Layout.rightMargin: 10

                    IconLabel {
                        height: 20
                        width: 20
                        anchors.centerIn: parent
                        icon {
                            width: 20
                            height: 20
                            source: {
                                if (delg.type & CallHistoryItem.Type.JitsiMeetCall && !(delg.type & CallHistoryItem.Type.SIPCall)) {
                                    return Icons.videoCall
                                }
                                if (delg.type & CallHistoryItem.Type.IncomingBlocked) {
                                    return Icons.dialogCancel
                                }
                                if (delg.type & CallHistoryItem.Type.Outgoing) {
                                    return Icons.callOutgoing
                                }
                                if (delg.isMissed) {
                                    return Icons.callMissed
                                }
                                return Icons.callIncoming
                            }
                        }
                    }
                }

                Item {
                    id: timesContainer
                    implicitHeight: timeLabel.implicitHeight + (durationLabel.visible ? durationLabel.implicitHeight : 0)
                    Layout.rightMargin: Theme.d
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    Layout.preferredWidth: Math.max(60,
                                                    timeTextLabel.implicitWidth + 2 * Theme.d,
                                                    durationTextLabel.implicitWidth + 2 * Theme.d)

                    Item {
                        id: timeLabel
                        implicitHeight: timeTextLabel.implicitHeight
                        anchors {
                            left: parent.left
                            right: parent.right
                            verticalCenter: parent.verticalCenter
                        }
                        states: [
                            State {
                                when: durationLabel.visible
                                AnchorChanges {
                                    target: timeLabel
                                    anchors {
                                        verticalCenter: undefined
                                        bottom: timeLabel.parent?.verticalCenter
                                    }
                                }
                            }
                        ]

                        IconLabel {
                            id: timeIconLabel
                            icon {
                                source: Icons.acceptTimeEvent
                                width: 18
                                height: 18
                            }
                            anchors {
                                left: parent.left
                                verticalCenter: parent.verticalCenter
                                verticalCenterOffset: 2
                            }

                            Accessible.ignored: true
                        }

                        Label {
                            id: timeTextLabel
                            text: Qt.formatDateTime(delg.time, qsTr("hh:mm"))
                            anchors {
                                right: parent.right
                                verticalCenter: parent.verticalCenter
                            }

                            Accessible.ignored: true
                        }
                    }

                    Item {
                        id: durationLabel
                        implicitHeight: durationTextLabel.implicitHeight
                        visible: delg.durationSeconds > 0
                        anchors {
                            left: parent.left
                            right: parent.right
                            top: parent.verticalCenter
                        }

                        IconLabel {
                            icon {
                                source: Icons.chronometer
                                width: 18
                                height: 18
                            }
                            anchors {
                                left: parent.left
                                verticalCenter: parent.verticalCenter
                            }

                            Accessible.ignored: true
                        }

                        Label {
                            id: durationTextLabel
                            text: ViewHelper.secondsToNiceText(delg.durationSeconds)
                            anchors {
                                right: parent.right
                                verticalCenter: parent.verticalCenter
                            }

                            Accessible.ignored: true
                        }
                    }
                }
            }

            function subscribeBuddyStatus() {
                const buddy = SIPManager.getBuddy(delg.remoteUrl)
                if (buddy !== null) {
                    buddy.subscribeToBuddyStatus()
                }
            }

            function removeEntry() {
                const id = delg.id
                const item = DialogFactory.createConfirmDialog({
                                 text: qsTr("Are you sure you really want to remove this entry?")
                             })
                item.accepted.connect(() => historyModel.removeEntry(id))
            }

            Component {
                id: historyListContextMenuComponent

                HistoryListContextMenu {
                    id: rowContextMenu
                    phoneNumber: delg.remotePhoneNumber
                    isFavorite: delg.isFavorite
                    isAnonymous: delg.isAnonymous
                    isBlocked: delg.isBlocked
                    isSipSubscriptable: delg.hasBuddyState
                    isReady: delg.isReady
                    isOpenChatAvailable: !!aggregatedRooms.bestMatchingChatRoom
                    showRemove: true

                    onCallClicked: () => SIPCallManager.call(delg.account, delg.remoteUrl, delg.contactId)
                    onCallAsClicked: (identityId) => SIPCallManager.call(delg.account, delg.remoteUrl, delg.contactId, identityId)
                    onNotifyWhenAvailableClicked: () => delg.subscribeBuddyStatus()
                    onBlockTemporarilyClicked: () => SIPCallManager.toggleTemporaryBlock(delg.contactId, delg.remotePhoneNumber)
                    onChatClicked: () => {
                                       const room = aggregatedRooms.bestMatchingChatRoom
                                       if (!room) {
                                           return
                                       }
                                       const provider = room.chatProvider()
                                       if (provider) {
                                           ViewHelper.showChatRoom(provider, room.id)
                                       }
                                   }
                    onRemoveItem: () => delg.removeEntry()
                }
            }

            Component {
                id: jitsiHistoryListContextMenuComponent

                JitsiHistoryListContextMenu {
                    id: rowJitsiContextMenu
                    isFavorite: delg.isFavorite
                    roomName: delg.remotePhoneNumber
                    showRemove: true
                    width: 230

                    onCallClicked: () => ViewHelper.requestMeeting(delg.remoteUrl)
                    onRemoveItem: () => delg.removeEntry()
                }
            }

            TapHandler {
                enabled: !delg.isAnonymous
                gesturePolicy: TapHandler.WithinBounds
                grabPermissions: PointerHandler.ApprovesTakeOverByAnything
                exclusiveSignals: TapHandler.SingleTap | TapHandler.DoubleTap
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onDoubleTapped: () => {
                    if (delg.isSIPCall) {
                        SIPCallManager.call(delg.account, delg.remoteUrl, delg.contactId)
                    } else if (delg.isJitsiMeetCall && !VideoCallHelper.hasActiveVideoCall) {
                        ViewHelper.requestMeeting(delg.remoteUrl)
                    }
                }
                onSingleTapped: (_, mouseButton) => {
                    if (mouseButton === Qt.LeftButton) {
                        const room = aggregatedRooms.bestMatchingChatRoom
                        if (!room) {
                            return
                        }
                        const provider = room.chatProvider()
                        if (provider) {
                            ViewHelper.showChatRoom(provider, room.id)
                        }
                    } else if (mouseButton === Qt.RightButton) {
                        if (delg.isSIPCall) {
                            historyListContextMenuComponent.createObject(delg).popup()
                        } else if (delg.isJitsiMeetCall) {
                            jitsiHistoryListContextMenuComponent.createObject(delg).popup()
                        }
                    }
                }
            }

            HoverHandler {
                id: rowHoverHandler
                enabled: !delg.isAnonymous
            }
        }
    }
}
