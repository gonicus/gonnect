pragma ComponentBehavior: Bound

import QtQuick
import base

BaseWindow {
    id: control
    width: control.dialogWidth
    height: control.dialogHeight
    visible: true
    title: qsTr("Dialog")
    resizable: false

    property int dialogWidth: 510
    property int dialogHeight: 354

    minimumWidth: control.dialogWidth
    minimumHeight: control.dialogHeight
    maximumWidth: control.dialogWidth
    maximumHeight: control.dialogHeight
}
