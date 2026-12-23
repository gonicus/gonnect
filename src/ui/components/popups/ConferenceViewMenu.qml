pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Material
import base

Popup {
    id: control
    contentWidth: Math.max(viewModeColumn.implicitWidth, sortColumn.implicitWidth)
    contentHeight: menuColumn.implicitHeight

    required property int viewMode
    required property int sortStrategy

    signal viewModeSelected(mode : int)
    signal sortStrategySelected(strategy : int)

    ButtonGroup {
        id: viewModeButtonGroup
    }
    ButtonGroup {
        id: sortButtonGroup
    }

    Column {
        id: menuColumn
        spacing: Theme.d / 2

        Column {
            id: viewModeColumn

            Repeater {
                model: [
                    {
                        mode: ConferenceVideoView.ViewMode.Grid,
                        text: qsTr("Tile view")
                    }, {
                        mode: ConferenceVideoView.ViewMode.Stage,
                        text: qsTr("Stage")
                    }
                ]

                delegate: RadioButton {
                    id: viewModeDelg
                    text: viewModeDelg.modelData.text
                    checked: control.viewMode === viewModeDelg.modelData.mode

                    required property var modelData

                    ButtonGroup.group: viewModeButtonGroup

                    onToggled: () => {
                                   control.viewModeSelected(viewModeDelg.modelData.mode)
                                   control.close()
                               }
                }
            }
        }

        Rectangle {
            color: Theme.borderColor
            width: control.availableWidth
            height: 1
        }

        Column {
            id: sortColumn

            Repeater {
                model: [
                    ConferenceTileProxyModel.SortStrategy.Alphabetical,
                    ConferenceTileProxyModel.SortStrategy.LatestActivity,
                    ConferenceTileProxyModel.SortStrategy.JoinTime
                ]
                delegate: RadioButton {
                    id: sortDelg

                    required property int modelData

                    text: EnumTranslation.conferenceTileSortStrategy(sortDelg.modelData)
                    checked: control.sortStrategy === sortDelg.modelData

                    ButtonGroup.group: sortButtonGroup

                    onToggled: () => {
                                   control.sortStrategySelected(sortDelg.modelData)
                                   control.close()
                               }
                }
            }
        }
    }
}
