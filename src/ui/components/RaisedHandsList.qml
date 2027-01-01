pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Material
import base

Item {
    id: control

    property alias conferenceConnector: usersModel.conferenceConnector

    readonly property alias count: userListView.count
    readonly property bool isModerator: control.conferenceConnector?.ownRole === ConferenceUser.Role.Moderator ?? false

    Timer {
        id: tickTimer
        interval: 1000
        running: userListView.count > 0
        repeat: true
    }

    ListView {
        id: userListView
        topMargin: 10
        bottomMargin: 10
        anchors {
            top: parent.top
            bottom: lowerAllButton.visible ? lowerAllButton.top : parent.bottom
            left: parent.left
            right: parent.right
        }
        model: RaisedHandsProxyModel {
            UsersModel {
                id: usersModel
            }
        }

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Raised hands user list")
        Accessible.description: qsTr("List of all the users who have raised their hand")

        delegate: Item {
            id: delg
            height: 54
            anchors {
                left: parent?.left
                right: parent?.right
            }

            required property string id
            required property string displayName
            required property int role
            required property date handRaisedDateTime

            readonly property bool isModerator: delg.role === ConferenceUser.Role.Moderator
            readonly property bool isMe: delg.id === control.conferenceConnector?.ownId ?? false

            Accessible.role: Accessible.ListItem
            Accessible.name: delg.displayName
            Accessible.description: [delg.isModerator ? qsTr("moderator") : "",
                                     delg.isMe ? qsTr("it's you") : ""].filter((s) => s !== "").join(", ")

            AvatarImage {
                id: avatarImage
                initials: ViewHelper.initials(delg.displayName) || qsTr("?")
                size: 40
                anchors {
                    left: parent.left
                    leftMargin: 20
                    verticalCenter: parent.verticalCenter
                }
            }

            Label {
                id: adminCrown
                text: "👑"
                rotation: 20
                visible: delg.isModerator
                font.pixelSize: Theme.fontSizeExtraLarge
                anchors {
                    horizontalCenter: avatarImage.horizontalCenter
                    horizontalCenterOffset: 9
                    verticalCenter: avatarImage.top
                }

                Accessible.ignored: true
            }

            Column {
                id: labelCol

                anchors {
                    verticalCenter: parent.verticalCenter
                    left: avatarImage.right
                    right: lowerHandButton.visible ? lowerHandButton.left : parent.right
                    leftMargin: 10
                    rightMargin: 20
                }

                Label {
                    id: nameLabel
                    text: delg.displayName || qsTr("Unnamed user")
                    wrapMode: Label.WordWrap
                    maximumLineCount: 2
                    elide: Label.ElideRight
                    font.weight: Font.Medium
                    anchors {
                        left: parent.left
                        right: parent.right
                    }
                }

                Label {
                    id: timeLabel
                    wrapMode: Label.WordWrap
                    elide: Label.ElideRight
                    color: Theme.secondaryTextColor
                    anchors {
                        left: parent.left
                        right: parent.right
                    }

                    function updateTime() {
                        timeLabel.text = ViewHelper.secondsToNiceText(Math.floor((new Date() - delg.handRaisedDateTime) / 1000))
                    }

                    Component.onCompleted: () => timeLabel.updateTime()

                    Connections {
                        target: tickTimer
                        function onTriggered() {
                            timeLabel.updateTime()
                        }
                    }
                }
            }

            ListItemButton {
                id: lowerHandButton
                visible: delg.isMe || control.isModerator
                iconPath: Icons.transformBrowse
                toolTipText: qsTr("Lower hand of %1").arg(delg.displayName)
                anchors {
                    verticalCenter: parent.verticalCenter
                    right: parent.right
                    rightMargin: 20
                }

                Accessible.onPressAction: () => control.conferenceConnector.lowerHand(delg.id)

                onClicked: (_, mouseButton) => {
                               if (mouseButton === Qt.LeftButton) {
                                   control.conferenceConnector.lowerHand(delg.id)
                               }
                           }

            }
        }
    }

    Button {
        id: lowerAllButton
        visible: control.isModerator
        enabled: userListView.count > 0
        text: qsTr("Lower all")
        anchors {
            bottom: parent.bottom
            bottomMargin: 2 * Theme.d
            horizontalCenter: parent.horizontalCenter
        }

        onClicked: () => control.conferenceConnector.lowerAllHands()

        Accessible.name: qsTr("Lower all hands")
    }
}
