pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import base

ColumnLayout {
    id: control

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

