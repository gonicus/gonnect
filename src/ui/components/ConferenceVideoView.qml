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

                readonly property ConferenceVideoSource presenterSource: conferenceStage.presenterCameraSource
                readonly property real shareAspectRatio: stageTile.videoSourceRect.height > 0
                                                         ? (stageTile.videoSourceRect.width / stageTile.videoSourceRect.height)
                                                         : (16 / 9)
                readonly property real shareImageWidth: Math.min(stageArea.width,
                                                                 stageArea.height * stageArea.shareAspectRatio)
                readonly property real shareImageHeight: Math.min(stageArea.height,
                                                                  stageArea.width / stageArea.shareAspectRatio)
                readonly property real spaceBelow: stageArea.height - stageArea.shareImageHeight - control.tileSpacing
                readonly property bool isPresenterBelow: stageArea.presenterSource !== null && stageArea.spaceBelow >= Theme.d * 9

                ConferenceVideoTile {
                    id: stageTile
                    visible: !conferenceStage.isOwnScreenShare && conferenceStage.user !== null
                    isUserLabelVisible: stageArea.presenterSource === null
                    height: stageArea.isPresenterBelow ? stageArea.shareImageHeight : stageArea.height
                    userId: conferenceStage.user?.id ?? ""
                    source: conferenceStage.source
                    conferenceConnector: control.conferenceConnector
                    anchors {
                        left: parent.left
                        right: parent.right
                        top: parent.top
                    }
                }

                Rectangle {
                    id: presenterFrame
                    visible: stageArea.presenterSource !== null
                    color: Theme.backgroundColor
                    radius: Theme.d + presenterFrame.framePadding
                    width: Math.round(presenterFrame.tileHeight * 16 / 9) + 2 * presenterFrame.framePadding
                    height: presenterFrame.tileHeight + 2 * presenterFrame.framePadding
                    x: stageArea.isPresenterBelow
                       ? 0
                       : (stageArea.width - stageArea.shareImageWidth) / 2 + Theme.d
                    y: stageArea.isPresenterBelow
                       ? (stageArea.height - presenterFrame.height)
                       : (stageArea.height + stageArea.shareImageHeight) / 2 - Theme.d - presenterFrame.height

                    readonly property int framePadding: stageArea.isPresenterBelow ? 0 : (Theme.d / 2)
                    readonly property int tileHeight: stageArea.isPresenterBelow
                                                      ? Math.floor(Math.min(stageArea.spaceBelow,
                                                                            stageArea.width * 9 / 16))
                                                      : Math.round(Math.max(Theme.d * 12,
                                                                            stageArea.shareImageWidth / 4) * 9 / 16)

                    ConferenceVideoTile {
                        userId: conferenceStage.user?.id ?? ""
                        source: stageArea.presenterSource
                        conferenceConnector: control.conferenceConnector
                        anchors {
                            fill: parent
                            margins: presenterFrame.framePadding
                        }
                    }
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
