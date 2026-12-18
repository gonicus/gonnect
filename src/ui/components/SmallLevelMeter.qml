pragma ComponentBehavior: Bound

import QtQuick
import base

Item {
    id: control
    implicitWidth: Theme.d
    implicitHeight: 4 * Theme.d

    /// Value between 0.0 and 1.0
    property real level

    Rectangle {
        id: redPart
        height: control.height * 0.15
        color: Theme.redColor
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
        }
    }

    Rectangle {
        id: yellowPart
        height: control.height * 0.20
        color: Theme.orangeColor
        anchors {
            top: redPart.bottom
            left: parent.left
            right: parent.right
        }
    }

    Rectangle {
        id: greenPart
        color: Theme.greenColor
        anchors {
            top: yellowPart.bottom
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
    }

    Rectangle {
        id: negativeOverlay
        color: Theme.borderColor
        height: (1.0 - control.level) * control.height
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
        }
    }
}
