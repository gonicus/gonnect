pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.impl
import base

Item {
    id: control
    width: control.size
    height: control.size

    property int size: Theme.d * 2
    property bool isVerified

    IconLabel {
        id: icon
        width: control.size
        height: control.size
        icon {
            source: control.isVerified ? Icons.securityHigh : Icons.securityMedium
            width: control.size
            height: control.size
        }
    }
}
