pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Material
import base

Item {
    id: control

    property alias conferenceConnector: usersModel.conferenceConnector

    readonly property alias count: userListView.count

    ListView {
        id: userListView
        anchors.fill: parent
        topMargin: 10
        bottomMargin: 10
        model: UsersModel {
            id: usersModel
        }

        Accessible.role: Accessible.List
        Accessible.name: qsTr("User list")
        Accessible.description: qsTr("List of all the users of the current chat room")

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
            required property string email
            required property bool isAuthenticated

            readonly property bool isModerator: delg.role === ConferenceUser.Role.Moderator
            readonly property bool isMe: delg.id === control.conferenceConnector?.ownId ?? false
            readonly property bool canBecomeModerator: !delg.isMe && control.conferenceConnector?.ownRole === ConferenceUser.Role.Moderator
            readonly property Contact contact: delg.isMe ? ViewHelper.currentUser
                                                         : ((delg.isAuthenticated && delg.email)
                                                            ? ContactHelper.lookupByEmail(delg.email)
                                                            : null)

            Accessible.role: Accessible.ListItem
            Accessible.name: delg.displayName
            Accessible.description: [delg.isAuthenticated ? qsTr("verified") : "",
                                     delg.isModerator ? qsTr("moderator") : "",
                                     delg.isMe ? qsTr("it's you") : ""].filter((s) => s !== "").join(", ")

            Rectangle {
                id: selectedBackground
                visible: control.conferenceConnector.largeVideoUser?.id === delg.id
                color: Theme.backgroundOffsetHoveredColor
                radius: 4
                anchors {
                    fill: parent
                    leftMargin: 10
                    rightMargin: 10
                }
            }

            Rectangle {
                id: hoverBackground
                visible: userHoverHandler.hovered
                color: Theme.backgroundOffsetHoveredColor
                radius: 4
                anchors {
                    fill: parent
                    leftMargin: 10
                    rightMargin: 10
                }
            }

            AvatarImage {
                id: avatarImage
                initials: ViewHelper.initials(delg.displayName) || qsTr("?")
                source: delg.contact?.avatarUrl ?? ""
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

            VerifiedIcon {
                id: verfiedIcon
                isVerified: delg.isAuthenticated
                anchors {
                    left: avatarImage.right
                    leftMargin: 10
                    verticalCenter: parent.verticalCenter
                }

                Accessible.ignored: true
            }

            Label {
                id: nameLabel
                text: delg.displayName || qsTr("Unnamed user")
                wrapMode: Label.WordWrap
                maximumLineCount: 2
                elide: Label.ElideRight
                font.weight: Font.Medium
                anchors {
                    verticalCenter: parent.verticalCenter
                    left: verfiedIcon.right
                    right: parent.right
                    leftMargin: Theme.d / 2
                    rightMargin: 20
                }

                Accessible.ignored: true
            }

            HoverHandler {
                id: userHoverHandler
            }

            TapHandler {
                gesturePolicy: TapHandler.WithinBounds
                grabPermissions: PointerHandler.ApprovesTakeOverByAnything
                exclusiveSignals: TapHandler.SingleTap
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onTapped: (_, mouseButton) => {
                    if (mouseButton === Qt.RightButton) {
                        if (delg.canBecomeModerator) {
                            userContextMenuComponent.createObject(delg).popup()
                        }
                    } else {
                        if (control.conferenceConnector.largeVideoUser?.id === delg.id) {
                            control.conferenceConnector.setLargeVideoUserById("")
                        } else {
                            control.conferenceConnector.setLargeVideoUserById(delg.id)
                        }
                    }
                }
            }

            Component {
                id: userContextMenuComponent

                Menu {
                    id: userContextMenu
                    onClosed: () => userContextMenu.destroy()

                    MenuItem {
                        id: userKick
                        text: qsTr("Kick")
                        onClicked: () => control.conferenceConnector.kickUser(delg.id)
                    }
                    MenuItem {
                        id: userMakeMod
                        enabled: !delg.isModerator
                        text: qsTr("Make moderator")
                        onClicked: () => control.conferenceConnector.grantUserRole(delg.id, ConferenceUser.Role.Moderator)
                    }
                }
            }
        }
    }
}
