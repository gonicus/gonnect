pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes
import QtMultimedia
import base

// VideoOutput with rounded corners (clip only cuts rectangles)
Item {
    id: control

    property real radius: 0
    property color surroundingColor: Theme.backgroundColor
    readonly property alias videoSink: videoOutput.videoSink
    readonly property alias sourceRect: videoOutput.sourceRect

    component Corner: Shape {
        id: corner
        width: control.radius
        height: control.radius
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            fillColor: control.surroundingColor
            strokeColor: "transparent"
            startX: 0
            startY: 0

            PathLine {
                x: control.radius
                y: 0
            }
            PathArc {
                x: 0
                y: control.radius
                radiusX: control.radius
                radiusY: control.radius
                direction: PathArc.Counterclockwise
            }
            PathLine {
                x: 0
                y: 0
            }
        }
    }

    VideoOutput {
        id: videoOutput
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectFit
    }

    Corner {
        anchors {
            left: parent.left
            top: parent.top
        }
    }

    Corner {
        rotation: 90
        anchors {
            right: parent.right
            top: parent.top
        }
    }

    Corner {
        rotation: 180
        anchors {
            right: parent.right
            bottom: parent.bottom
        }
    }

    Corner {
        rotation: 270
        anchors {
            left: parent.left
            bottom: parent.bottom
        }
    }
}
