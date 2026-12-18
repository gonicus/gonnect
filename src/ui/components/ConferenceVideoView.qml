pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls.Material
import base

Item {
    id: control

    enum ViewMode {
        Grid,
        Stage
    }

    signal setViewMode(mode : int)

    required property IConferenceConnector conferenceConnector
    required property int viewMode
    required property int sortStrategy

    property bool isStageForced: false
    readonly property int effectiveViewMode: control.isStageForced ? ConferenceVideoView.ViewMode.Stage : control.viewMode

    readonly property int tileSpacing: Theme.d
    readonly property int minimumTileWidth: Theme.d * 16

    QtObject {
        id: internal

        property ConferenceVideoSource remoteScreenShare: null
    }

    component Tile: ConferenceVideoTile {
        id: tile
        userId: tile.model?.id ?? ""
        source: tile.model?.isScreenShare ? tile.model.screenShareSource : (tile.model?.cameraSource ?? null)

        required property var model

        function togglePinned() {
            const isPinned = tile.conferenceConnector.largeVideoUser?.id === tile.userId
            tile.conferenceConnector.setLargeVideoUserById(isPinned ? "" : tile.userId)
        }

        TapHandler {
            onTapped: () => tile.togglePinned()
        }

        Accessible.onPressAction: () => tile.togglePinned()
    }

    Connections {
        target: control.conferenceConnector
        function onLargeVideoUserChanged() {
            if (control.conferenceConnector.largeVideoUser) {
                control.setViewMode(ConferenceVideoView.ViewMode.Stage)
            }
        }
    }

    ConferenceTileProxyModel {
        id: tileModel
        ownId: control.conferenceConnector.ownId
        sortStrategy: control.sortStrategy

        ConferenceTileModel {
            conferenceConnector: control.conferenceConnector
            isScreenShareIncluded: control.effectiveViewMode === ConferenceVideoView.ViewMode.Grid
        }
    }

    ConferenceStage {
        id: conferenceStage
        conferenceConnector: control.conferenceConnector

        onElectionChanged: () => {
                               const remoteScreenShare = (conferenceStage.isScreenShare && !conferenceStage.isOwnScreenShare)
                                                         ? conferenceStage.source
                                                         : null

                               if (remoteScreenShare !== internal.remoteScreenShare) {
                                   internal.remoteScreenShare = remoteScreenShare
                                   control.isStageForced = remoteScreenShare !== null
                               }
                           }
    }

    Settings {
        id: stageSettings
        location: ViewHelper.userConfigPath
        category: "conference"

        property int stripWidth: Theme.d * 24
    }

    Loader {
        anchors.fill: parent
        sourceComponent: control.effectiveViewMode === ConferenceVideoView.ViewMode.Stage
                         ? stageComponent
                         : gridComponent
    }

    Component {
        id: gridComponent

        Item {
            id: grid

            readonly property var tileLayout: grid.computeTileLayout(grid.width, grid.height, tileGrid.count)

            // Largest 16:9 tile that lets all tiles fit into given area.
            // Below minimum width, tiles fill width and grid scrolls.
            function computeTileLayout(availableWidth : real, availableHeight : real, count : int) : var {
                let best = { columns : 1, width : 0 }

                for (let columns = 1; columns <= count; ++columns) {
                    const rows = Math.ceil(count / columns)
                    const widthByColumns = availableWidth / columns - control.tileSpacing
                    const widthByRows = (availableHeight / rows - control.tileSpacing) * 16 / 9
                    const width = Math.floor(Math.min(widthByColumns, widthByRows))

                    if (width > best.width) {
                        best = { columns, width }
                    }
                }

                if (best.width < control.minimumTileWidth) {
                    const columns = Math.max(1, Math.floor(availableWidth / (control.minimumTileWidth + control.tileSpacing)))
                    best = {
                        columns,
                        width: Math.floor(availableWidth / columns - control.tileSpacing)
                    }
                }

                return {
                    columns: best.columns,
                    width: best.width,
                    height: Math.floor(best.width * 9 / 16)
                }
            }

            GridView {
                id: tileGrid
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: tileModel
                cellWidth: grid.tileLayout.width + control.tileSpacing
                cellHeight: grid.tileLayout.height + control.tileSpacing
                width: grid.tileLayout.columns * tileGrid.cellWidth
                height: Math.min(grid.height, tileGrid.contentHeight)
                anchors.centerIn: parent

                ScrollBar.vertical: ScrollBar {}

                delegate: Item {
                    id: cell
                    width: tileGrid.cellWidth
                    height: tileGrid.cellHeight

                    required property var model

                    Tile {
                        width: grid.tileLayout.width
                        height: grid.tileLayout.height
                        anchors.centerIn: parent
                        model: cell.model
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

            onResizingChanged: () => {
                                   if (!stageSplit.resizing) {
                                       stageSettings.stripWidth = Math.round(strip.width)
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

                    Accessible.onPressAction: () => control.conferenceConnector.setLargeVideoUserById("")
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

                TapHandler {
                    enabled: control.conferenceConnector.largeVideoUser !== null
                    onTapped: () => control.conferenceConnector.setLargeVideoUserById("")
                }
            }

            ListView {
                id: strip
                clip: true
                spacing: control.tileSpacing
                model: tileModel

                SplitView.preferredWidth: stageSettings.stripWidth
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
