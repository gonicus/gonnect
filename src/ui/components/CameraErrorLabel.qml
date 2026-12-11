import QtQuick
import QtQuick.Controls
import base

Label {
    id: control

    color: Theme.secondaryTextColor
    wrapMode: Text.Wrap
    horizontalAlignment: Text.AlignHCenter
    font.pixelSize: Theme.fontSizeSmall
    text: qsTr("Camera not available")
          + "\n"
          + VideoManager.cameraError
          + (control.retryHint !== "" ? "\n" + control.retryHint : "")

    property string retryHint: qsTr("Switch the camera off and on again to retry.")

    Accessible.role: Accessible.AlertMessage
    Accessible.name: control.text
}
