pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.impl
import base

Column {
    id: control
    spacing: Theme.d / 2

    property alias text: itemLabel.text
    property alias iconPath: iconItem.icon.source
    property alias isSwitchChecked: onOffSwitch.checked
    property alias isSwitchVisible: onOffSwitch.visible

    property string accessibleId

    signal switchToggled

    Accessible.id: control.accessibleId
    Accessible.role: Accessible.Grouping
    Accessible.name: control.text

    Item {
        id: topRow
        implicitHeight: Math.max(iconItem.implicitHeight,
                                 itemLabel.implicitHeight,
                                 onOffSwitch.implicitHeight)
        anchors {
            left: parent.left
            right: parent.right
        }

        IconLabel {
            id: iconItem
            icon {
                width: 20
                height: 20
            }
            anchors {
                left: parent.left
                verticalCenter: parent.verticalCenter
            }

            Accessible.ignored: true
        }

        Label {
            id: itemLabel
            elide: Text.ElideRight
            anchors {
                left: iconItem.right
                right: onOffSwitch.left
                leftMargin: Theme.d / 2
                rightMargin: Theme.d / 2
                verticalCenter: parent.verticalCenter
            }

            Accessible.ignored: true
        }

        Switch {
            id: onOffSwitch
            padding: 0
            rightPadding: 0
            leftPadding: 0
            anchors {
                right: parent.right
                rightMargin: -Theme.d / 2
                verticalCenter: parent.verticalCenter
            }

            onToggled: () => control.switchToggled()

            Accessible.id: control.accessibleId + ".switch"
            Accessible.name: control.text
        }
    }
}
