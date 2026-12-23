pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import QtQuick.Controls.impl
import QtQuick.Controls.Material
import base

BaseWindow {
    id: control
    objectName: "pageCreationWindow"
    title: control.newPage ? qsTr("Create new dashboard page") : qsTr("Edit dashboard page")
    width: control.fixedWidth
    height: control.fixedHeight
    visible: true
    resizable: false
    showMinimizeButton: false
    showMaximizeButton: false

    minimumWidth: control.fixedWidth
    minimumHeight: control.fixedHeight
    maximumWidth: control.fixedWidth
    maximumHeight: control.fixedHeight

    readonly property int fixedWidth: 600
    readonly property int fixedHeight: 340

    required property string pageId

    property bool newPage: false
    property int selection: -1

    signal accepted(string name, string iconId)

    function prefill(iconId : string, name : string) {
        titleEntry.text = name
        iconSelection.currentValue = iconId
    }

    Component.onCompleted: {
        titleEntry.forceActiveFocus()
    }

    readonly property Connections editModeConnections: Connections {
        target: SM
        function onUiEditModeChanged() {
            if (!SM.uiEditMode) {
                control.close()
            }
        }
    }

    readonly property Connections windowConnections: Connections {
        target: control
        function onClosing() {
            SM.uiHasActiveEditDialog = false
        }
    }

    ColumnLayout {
        id: pageOptions
        spacing: 5
        anchors {
            fill: parent
            margins: 20
        }

        Label {
            id: titleLabel
            text: qsTr("Name")

            Accessible.name: qsTr("Page name")
        }

        TextField {
            id: titleEntry
            Layout.fillWidth: true
            onAccepted: () => pageConfirm.click()

            Accessible.name: qsTr("Enter the page name")
        }

        Label {
            id: iconLabel
            text: qsTr("Icon")

            Accessible.name: qsTr("Page icon label")
        }

        ComboBox {
            id: iconSelection
            valueRole: "iconId"
            Layout.preferredWidth: parent.width / 4

            model: ListModel {
                id: iconEntries

                // iconId must be one of those loaded by Icons class (e.g. Icons.userHome => "userHome")

                ListElement { iconId: "dashboardShow" }
                ListElement { iconId: "folderTable" }
                ListElement { iconId: "officeChartBar" }
                ListElement { iconId: "officeChartLine" }
                ListElement { iconId: "officeChartPie" }
                ListElement { iconId: "userHome" }
                ListElement { iconId: "folderOpen" }
                ListElement { iconId: "userGroupNew" }
                ListElement { iconId: "callStart" }
                ListElement { iconId: "dialogMessages" }
                ListElement { iconId: "emojiFoodSymbolic" }
                ListElement { iconId: "cardView" }
                ListElement { iconId: "compass" }
                ListElement { iconId: "documentOpenFolder" }
                ListElement { iconId: "documentShare" }
                ListElement { iconId: "findLocation" }
                ListElement { iconId: "mailMarkUnread" }
            }

            Accessible.name: qsTr("Page icon selection")
            Accessible.description: qsTr("Select the page icon for the dashboard page")

            delegate: ItemDelegate {
                id: iconDelg
                width: parent.width

                font.family: iconSelection.font.family
                font.weight: iconSelection.font.weight
                font.pixelSize: iconSelection.font.pixelSize

                Accessible.description: qsTr("Currently selected page icon option")

                contentItem: RowLayout {
                    spacing: 10
                    Layout.alignment: Qt.AlignVCenter | Qt.AlignHCenter

                    IconLabel {
                        icon {
                            source: Icons[iconDelg.iconId]
                            width: 32
                            height: 32
                        }
                    }
                }

                required property string iconId
            }

            contentItem: RowLayout {
                spacing: 10
                Layout.alignment: Qt.AlignVCenter | Qt.AlignHCenter

                IconLabel {
                    leftPadding: 15
                    icon {
                        source: iconSelection.currentIndex >= 0
                                ? Icons[iconEntries.get(iconSelection.currentIndex).iconId]
                                : ""
                        width: 32
                        height: 32
                    }
                }
            }

            onCurrentIndexChanged: {
                const currentIndex = iconSelection.currentIndex
                control.selection = currentIndex
            }
        }

        RowLayout {
            id: pageButtons
            spacing: 10
            Layout.fillWidth: true
            layoutDirection: Qt.RightToLeft
            Layout.alignment: Qt.AlignRight | Qt.AlignBottom

            Button {
                id: pageCancel
                text: qsTr("Cancel")

                onClicked: () => control.close()

                Accessible.name: qsTr("Cancel page modifcation")
                Accessible.description: qsTr("Cancel button to exit the page creation/update window")
            }

            Button {
                id: pageConfirm
                highlighted: true
                icon.source: Icons.checkbox
                text: control.newPage ? qsTr("Create") : qsTr("Save")

                onClicked: () => {
                    control.accepted(titleEntry.text.trim(),
                                     iconEntries.get(iconSelection.currentIndex).iconId)
                    control.close()
                }

                Accessible.name: pageConfirm.text + qsTr("page")
                Accessible.description: control.newPage
                                        ? qsTr("Confirmation button to create the new dashboard page")
                                        : qsTr("Confirmation button to apply changes to the dashboard page")
            }
        }
    }
}
