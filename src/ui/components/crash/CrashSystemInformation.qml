pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import base

ListView {
    id: control
    clip: true
    model: SentryController.pendingCrashContext

    section.property: "section"
    section.delegate: Label {
        id: sectionDelg
        text: sectionDelg.section
        font.weight: Font.DemiBold

        required property string section
    }

    ScrollBar.vertical: ScrollBar {
        id: scrollBar
        policy: control.contentHeight > control.height
                ? ScrollBar.AlwaysOn
                : ScrollBar.AlwaysOff
    }

    delegate: RowLayout {
        id: delg
        anchors {
            left: parent?.left
            right: parent?.right
            rightMargin: scrollBar.width + Theme.d
        }

        required property var model
        required property string key
        required property string value
        required property bool isIncluded

        CheckBox {
            id: includeContextCheckBox
            checked: delg.isIncluded
            text: delg.key
            onToggled: () => delg.model.isIncluded = includeContextCheckBox.checked

            Layout.preferredWidth: control.width * 0.38
        }

        Label {
            Layout.fillWidth: true
            elide: Text.ElideRight
            opacity: delg.isIncluded ? 1 : 0.4
            text: delg.value
        }
    }
}
