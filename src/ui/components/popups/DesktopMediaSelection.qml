pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Material
import base

Item {
    id: control

    implicitWidth: 30 * Theme.d
    implicitHeight: container.implicitHeight

    property var request
    property bool isScreenSelection

    QtObject {
        id: internal

        property bool isAnswered: false

        readonly property var sourceModel: control.isScreenSelection
                                           ? control.request?.screensModel
                                           : control.request?.windowsModel
    }

    function share() {
        const index = internal.sourceModel.index(sourceList.currentIndex, 0)

        if (control.isScreenSelection) {
            control.request.selectScreen(index);
        } else {
            control.request.selectWindow(index);
        }

        internal.isAnswered = true
        control.close()
    }

    function cancel() {
        control.request.cancel()
        internal.isAnswered = true
        control.close()
    }

    function close() {
        ViewHelper.topDrawer.loader.sourceComponent = undefined
    }

    Component.onDestruction: () => {
                                 if (!internal.isAnswered) {
                                     control.request?.cancel()
                                 }
                             }

    Column {
        id: container
        topPadding: 2 * Theme.d
        spacing: 2 * Theme.d
        anchors {
            left: parent.left
            right: parent.right
            verticalCenter: parent.verticalCenter
        }

        Accessible.id: "conference.desktop-media.selection"
        Accessible.role: Accessible.Grouping
        Accessible.name: control.isScreenSelection ? qsTr("Select screen to share") : qsTr("Select window to share")

        Label {
            wrapMode: Text.Wrap
            text: control.isScreenSelection
                  ? qsTr("Which screen do you want to share?")
                  : qsTr("Which window do you want to share?")
            anchors {
                left: parent.left
                right: parent.right
            }
        }

        ListView {
            id: sourceList
            model: internal.sourceModel
            currentIndex: -1
            clip: true
            implicitHeight: Math.min(sourceList.contentHeight, 30 * Theme.d)
            anchors {
                left: parent.left
                right: parent.right
            }

            ScrollBar.vertical: ScrollBar {}

            delegate: ItemDelegate {
                id: delg
                text: delg.model.display
                highlighted: delg.ListView.isCurrentItem
                anchors {
                    left: parent?.left
                    right: parent?.right
                }

                required property int index
                required property var model

                onClicked: () => sourceList.currentIndex = delg.index
                onDoubleClicked: () => {
                                     sourceList.currentIndex = delg.index
                                     control.share()
                                 }

                Accessible.id: "conference.desktop-media.source"
                Accessible.name: delg.text
            }
        }

        Row {
            spacing: 2 * Theme.d
            anchors.horizontalCenter: parent.horizontalCenter

            Button {
                text: qsTr("Cancel")
                onClicked: () => control.cancel()

                Accessible.id: "conference.desktop-media.cancel"
            }

            Button {
                text: qsTr("Share")
                highlighted: true
                enabled: sourceList.currentIndex >= 0

                onClicked: () => control.share()

                Accessible.id: "conference.desktop-media.share"
            }
        }
    }
}
