pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import base

ColumnLayout {
    id: control

    readonly property alias shallSendDump: minidumpCheckBox.checked

    StackLayout.onIsCurrentItemChanged: () => {
                                            if (control.StackLayout.isCurrentItem) {
                                                rawReport.text = JSON.stringify(SentryController.reviewedCrashEvent(), null, 2)
                                            }
                                        }

    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: qsTr("The report lists %1 loaded libraries. They are required to assign the crash location to the source code.")
                .arg(SentryController.pendingCrashModuleCount)
    }

    CheckBox {
        id: minidumpCheckBox
        checked: true
        text: qsTr("Include memory dump (%1 KB) - required to analyze the crash, but cannot be displayed")
            .arg(Math.round(SentryController.pendingCrashMinidumpSize / 1024))
    }

    ScrollView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        ScrollBar.vertical.policy: ScrollBar.AlwaysOn
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOn

        TextArea {
            id: rawReport
            readOnly: true
            wrapMode: TextEdit.NoWrap
            font {
                family: "monospace"
                pixelSize: 12
            }
        }
    }
}

