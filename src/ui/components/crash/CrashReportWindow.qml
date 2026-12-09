pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import base

BaseWindow {
    id: control
    title: qsTr("Crash report")
    width: 900
    height: 650
    visible: true
    showMinimizeButton: false

    ColumnLayout {
        spacing: Theme.d
        anchors {
            fill: parent
            margins: Theme.d
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("GOnnect terminated unexpectedly during its last run. Below you see exactly what would be sent. Log messages have already been redacted automatically - you may edit or remove further information.")
        }

        TabBar {
            id: tabBar
            Layout.fillWidth: true

            TabButton {
                text: qsTr("Log messages")
            }
            TabButton {
                text: qsTr("System information")
            }
            TabButton {
                text: qsTr("Technical data")
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabBar.currentIndex

            CrashMessages { }

            CrashSystemInformation { }

            CrashTechnicalData { }
        }

        RowLayout {
            Layout.fillWidth: true

            CheckBox {
                id: autoSendCheckBox
                text: qsTr("Send crash reports automatically in the future")
            }

            Item {
                Layout.fillWidth: true
            }

            Button {
                text: qsTr("Don't send")
                onClicked: () => {
                               SentryController.discardCrashReport()
                               control.close()
                           }
            }

            Button {
                text: qsTr("Send")
                highlighted: true
                onClicked: () => {
                               if (autoSendCheckBox.checked) {
                                   SentryController.enableAutoSend()
                               }

                               SentryController.sendCrashReport()
                               control.close()
                           }
            }
        }
    }
}
