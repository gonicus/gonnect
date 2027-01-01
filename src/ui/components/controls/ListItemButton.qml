pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import base

Item {
    id: control
    implicitHeight: 40
    width: control.height

    Accessible.role: Accessible.Button
    Accessible.name: control.toolTipText

    ToolTip.visible: hoverHandler.hovered
    ToolTip.text: control.toolTipText

    property alias iconPath: iconLabel.icon.source
    property string toolTipText

    signal clicked(eventPoint eventPoint, int button)

    Rectangle {
        anchors.fill: parent
        radius: control.width / 2
        color: hoverHandler.hovered ? Theme.backgroundOffsetHoveredColor : 'transparent'
    }

    IconLabel {
        id: iconLabel
        anchors.centerIn: parent
        icon {
            width: 24
            height: 24
            color: control.enabled ? Theme.primaryTextColor : Theme.secondaryInactiveTextColor
        }
    }

    TapHandler {
        gesturePolicy: TapHandler.WithinBounds
        grabPermissions: PointerHandler.ApprovesTakeOverByAnything
        exclusiveSignals: TapHandler.SingleTap
        acceptedButtons: Qt.LeftButton | Qt.RightButton

        onTapped: (ev, mouseButton) => control.clicked(ev, mouseButton)
    }

    HoverHandler {
        id: hoverHandler
    }
}
