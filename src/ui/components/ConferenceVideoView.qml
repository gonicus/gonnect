pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Material
import base

Item {
    id: control

    enum ViewMode {
        Grid,
        Stage
    }

    required property IConferenceConnector conferenceConnector
    required property int viewMode
    required property int sortStrategy

    readonly property int tileSpacing: Theme.d

    component Tile: ConferenceVideoTile {
        id: tile
        userId: tile.model.id
        source: tile.model.cameraSource

        required property var model
    }

    ConferenceTileProxyModel {
        id: tileModel
        ownId: control.conferenceConnector.ownId
        sortStrategy: control.sortStrategy

        UsersModel {
            conferenceConnector: control.conferenceConnector
        }
    }

    ConferenceStage {
        id: conferenceStage
        conferenceConnector: control.conferenceConnector
    }

    Loader {
        anchors.fill: parent
        sourceComponent: (control.viewMode === ConferenceVideoView.ViewMode.Stage || conferenceStage.isScreenShare)
                         ? stageComponent
                         : gridComponent
    }

    Component {
        id: gridComponent

        Item {
            id: grid

            readonly property var tileLayout: grid.largestTileLayout(grid.width, grid.height, tileRepeater.count)

            // Largest 16:9 tile that lets all tiles fit into given area
            function largestTileLayout(availableWidth : real, availableHeight : real, count : int) : var {
                let best = { columns : 1, width : 0, height : 0 }

                for (let columns = 1; columns <= count; ++columns) {
                    const rows = Math.ceil(count / columns)
                    const widthByColumns = (availableWidth - (columns - 1) * control.tileSpacing) / columns
                    const widthByRows = (availableHeight - (rows - 1) * control.tileSpacing) / rows * 16 / 9
                    const width = Math.floor(Math.min(widthByColumns, widthByRows))

                    if (width > best.width) {
                        best = { columns, width, height: Math.floor(width * 9 / 16) }
                    }
                }

                return best
            }

            Flow {
                spacing: control.tileSpacing
                width: grid.tileLayout.columns * grid.tileLayout.width
                       + (grid.tileLayout.columns - 1) * control.tileSpacing
                anchors.centerIn: parent

                Repeater {
                    id: tileRepeater
                    model: tileModel
                    delegate: Tile {
                        width: grid.tileLayout.width
                        height: grid.tileLayout.height
                        conferenceConnector: control.conferenceConnector
                    }
                }
            }
        }
    }

    Component {
        id: stageComponent

        SplitView {
            id: stageSplit
            orientation: Qt.Horizontal

            handle: Item {
                id: splitHandle
                implicitWidth: Theme.d

                Rectangle {
                    width: 1
                    height: splitHandle.height
                    anchors.horizontalCenter: splitHandle.horizontalCenter
                    color: Theme.borderColor
                }
            }

            Item {
                id: stageArea
                SplitView.fillWidth: true

                ConferenceVideoTile {
                    visible: !conferenceStage.isOwnScreenShare && conferenceStage.user !== null
                    anchors.fill: parent
                    userId: conferenceStage.user?.id ?? ""
                    source: conferenceStage.source
                    conferenceConnector: control.conferenceConnector
                }

                Rectangle {
                    visible: conferenceStage.isOwnScreenShare
                    anchors.fill: parent
                    radius: Theme.d
                    color: Theme.backgroundSecondaryColor

                    Column {
                        spacing: Theme.d * 2
                        anchors.centerIn: parent

                        Label {
                            text: qsTr("You are sharing your screen")
                            anchors.horizontalCenter: parent.horizontalCenter
                        }

                        Button {
                            text: qsTr("Stop sharing")
                            anchors.horizontalCenter: parent.horizontalCenter
                            onClicked: () => control.conferenceConnector.setSharingScreen(false)
                        }
                    }
                }
            }

            ListView {
                id: strip
                clip: true
                spacing: control.tileSpacing
                model: tileModel

                SplitView.preferredWidth: Theme.d * 24
                SplitView.minimumWidth: Theme.d * 12
                SplitView.maximumWidth: stageSplit.width / 2

                ScrollBar.vertical: ScrollBar {}

                delegate: Tile {
                    width: strip.width
                    height: Math.round(strip.width * 9 / 16)
                    conferenceConnector: control.conferenceConnector
                }

            }
        }
    }
}
