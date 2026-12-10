pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import base

ListView {
    id: control
    clip: true
    model: SentryController.pendingCrashBreadcrumbs
    spacing: Theme.d

    Component.onCompleted: () => control.positionViewAtEnd()

    ScrollBar.vertical: ScrollBar {
        id: scrollBar
        policy: control.contentHeight > control.height
                ? ScrollBar.AlwaysOn
                : ScrollBar.AlwaysOff
    }

    delegate: GridLayout {
        id: delg
        anchors {
            left: parent?.left
            right: parent?.right
            rightMargin: scrollBar.width + Theme.d
        }

        required property var model
        required property string time
        required property string level
        required property string category
        required property string message
        required property bool isIncluded


        Label {
            opacity: 0.6
            font.pixelSize: Theme.fontSizeSmall
            text: `${delg.time} · ${delg.level} · ${delg.category}`

            Layout.row: 0
            Layout.column: 1
        }

        CheckBox {
            id: breadcrumbCheckBox
            checked: delg.isIncluded
            onToggled: () => delg.model.isIncluded = breadcrumbCheckBox.checked

            Layout.row: 1
            Layout.column: 0
        }

        TextField {
            id: messageField
            enabled: delg.isIncluded
            text: delg.message

            Layout.fillWidth: true
            Layout.row: 1
            Layout.column: 1

            Component.onCompleted: () => messageField.cursorPosition = 0
            onEditingFinished: () => delg.model.message = messageField.text
            onActiveFocusChanged: () => {
                                      if (!messageField.activeFocus) {
                                          messageField.cursorPosition = 0
                                      }
                                  }
        }
    }
}
