pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Material
import QtQuick.Effects
import base

Window {
    id: control
    flags: control.useOwnDecoration
               ? (Qt.Window | Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint | Qt.WindowMinimizeButtonHint)
               : Qt.Window
    color: control.useOwnDecoration ? 'transparent' : Theme.backgroundColor

    Material.accent: Theme.accentColor
    Material.theme: Theme.isDarkMode ? Material.Dark : Material.Light

    property bool resizable: false
    property alias windowHeaderComponent: windowHeaderLoader.sourceComponent
    property bool useOwnDecoration: Theme.useOwnDecoration
    property bool showMinimizeButton: true
    property bool showMaximizeButton: true
    property bool windowHeaderOverlapsContent: false

    WindowPixelRatio {
        id: pixelRatio
        window: control
    }

    WindowShadowMargins {
        window: control
        margin: control.useOwnDecoration && !control.isMaximized ? control.shadowMargin : 0
    }

    readonly property real devicePixelRatio: pixelRatio.ratio

    function snapToPixelGrid(value : real) : real {
        return Util.snapToPixelGrid(value, pixelRatio.quantum)
    }

    function snapWindowSize() {
        if (!control.resizable || pixelRatio.quantum <= 1 || control.isMaximized) {
            return
        }

        const quantum = pixelRatio.quantum
        const width = Math.round(control.width / quantum) * quantum
        const height = Math.round(control.height / quantum) * quantum

        if (width !== control.width) {
            control.width = width
        }
        if (height !== control.height) {
            control.height = height
        }
    }

    onWidthChanged: () => control.snapWindowSize()
    onHeightChanged: () => control.snapWindowSize()

    Connections {
        target: pixelRatio
        function onRatioChanged() {
            control.snapWindowSize()
        }
    }

    readonly property real windowHeaderHeight: control.snapToPixelGrid(4 * Theme.d + 6)

    property real windowHeaderPadding: control.useOwnDecoration
                                       ? windowHeaderLoader.height + 2 * control.shadowMargin
                                       : 0


    default property alias content: innerContainer.children

    readonly property bool isMaximized: [ Window.Maximized, Window.FullScreen ].includes(control.visibility)

    readonly property int shadowMargin: control.snapToPixelGrid(2 * Theme.d)
    readonly property int windowRadius: 15

    property Item activeSearchBox

    function focusSearchBox() {
        if (typeof control.activeSearchBox?.focusSearchBox === "function") {
            control.activeSearchBox.focusSearchBox()
            return
        }
        if (typeof windowHeaderLoader.item?.focusSearchBox === "function") {
            windowHeaderLoader.item.focusSearchBox()
        }
    }

    Page {
        id: containerPage
        anchors.fill: parent
        padding: control.useOwnDecoration && !control.isMaximized ? control.shadowMargin : 0

        background: Item {
            visible: control.useOwnDecoration

            // Shadow and outline taken from libadwaita
            RectangularShadow {
                id: ambientShadow
                anchors.fill: bgRect
                visible: !control.isMaximized
                radius: bgRect.radius
                color: Qt.rgba(0, 0, 0, control.active ? 0.16 : 0.10)
                blur: control.active ? 17 : 14
                spread: control.active ? 5 : 4
            }

            RectangularShadow {
                id: keyShadow
                anchors.fill: bgRect
                visible: !control.isMaximized && control.active
                radius: bgRect.radius
                color: Qt.rgba(0, 0, 0, 0.14)
                blur: 8
                spread: 1
            }

            RectangularShadow {
                id: outlineShadow
                anchors.fill: bgRect
                visible: !control.isMaximized
                radius: bgRect.radius
                color: Qt.rgba(0, 0, 0, 0.05)
                blur: 0
                spread: 1
            }

            Rectangle {
                id: bgRect
                color: Theme.backgroundColor
                radius: control.windowRadius
                anchors {
                    fill: parent
                    margins: control.isMaximized ? 0 : control.shadowMargin
                }
            }

            // This "copy" of bgRect is required such that the window remains crisp and does not require the layer
            Rectangle {
                id: bgMaskRect
                color: "black"
                visible: false
                radius: bgRect.radius
                anchors.fill: bgRect
                antialiasing: true
                layer {
                    enabled: true
                    smooth: true
                }
            }

            Item {
                id: dragHandlerContainer
                enabled: control.useOwnDecoration && control.resizable
                anchors.fill: parent

                readonly property alias borderWidth: control.shadowMargin

                /*
                 * This group of items map the border of the window into 8 different items. Each has a HoverHandler for
                 * the specific cursor shape and a DragHandler to start the resize action on the window.
                 *
                 * top left    |  top   |    top right
                 * ------------+--------+-------------
                 * left        |        |        right
                 * ------------+--------+-------------
                 * bottom left | bottom | bottom right
                 */

                Item {
                    id: topLeftBorder
                    width: dragHandlerContainer.borderWidth
                    height: dragHandlerContainer.borderWidth
                    anchors {
                        top: parent.top
                        left: parent.left
                    }

                    LayoutMirroring.enabled: false

                    Accessible.id: "window.border.top-left"

                    HoverHandler {
                        cursorShape: Qt.SizeFDiagCursor
                    }
                    DragHandler {
                        target: null
                        dragThreshold: 0
                        onActiveChanged: () => {
                            if (active) {
                                control.startSystemResize(Qt.LeftEdge | Qt.TopEdge)
                            }
                        }
                    }
                }

                Item {
                    id: topBorder
                    height: dragHandlerContainer.borderWidth
                    anchors {
                        top: parent.top
                        left: parent.left
                        right: parent.right
                        leftMargin: dragHandlerContainer.borderWidth
                        rightMargin: dragHandlerContainer.borderWidth
                    }

                    LayoutMirroring.enabled: false

                    Accessible.id: "window.border.top"

                    HoverHandler {
                        cursorShape: Qt.SizeVerCursor
                    }
                    DragHandler {
                        target: null
                        dragThreshold: 0
                        onActiveChanged: () => {
                            if (active) {
                                control.startSystemResize(Qt.TopEdge)
                            }
                        }
                    }
                }

                Item {
                    id: topRightBorder
                    width: dragHandlerContainer.borderWidth
                    height: dragHandlerContainer.borderWidth
                    anchors {
                        top: parent.top
                        right: parent.right
                    }
                    LayoutMirroring.enabled: false

                    Accessible.id: "window.border.top-right"

                    HoverHandler {
                        cursorShape: Qt.SizeBDiagCursor
                    }
                    DragHandler {
                        target: null
                        dragThreshold: 0
                        onActiveChanged: () => {
                            if (active) {
                                control.startSystemResize(Qt.TopEdge | Qt.RightEdge)
                            }
                        }
                    }
                }

                Item {
                    id: rightBorder
                    width: dragHandlerContainer.borderWidth
                    anchors {
                        right: parent.right
                        top: parent.top
                        bottom: parent.bottom
                        topMargin: dragHandlerContainer.borderWidth
                        bottomMargin: dragHandlerContainer.borderWidth
                    }
                    LayoutMirroring.enabled: false

                    Accessible.id: "window.border.right"

                    HoverHandler {
                        cursorShape: Qt.SizeHorCursor
                    }
                    DragHandler {
                        target: null
                        dragThreshold: 0
                        onActiveChanged: () => {
                            if (active) {
                                control.startSystemResize(Qt.RightEdge)
                            }
                        }
                    }
                }

                Item {
                    id: bottomRightBorder
                    width: dragHandlerContainer.borderWidth
                    height: dragHandlerContainer.borderWidth
                    anchors {
                        bottom: parent.bottom
                        right: parent.right
                    }
                    LayoutMirroring.enabled: false

                    Accessible.id: "window.border.bottom-right"

                    HoverHandler {
                        cursorShape: Qt.SizeFDiagCursor
                    }
                    DragHandler {
                        target: null
                        dragThreshold: 0
                        onActiveChanged: () => {
                            if (active) {
                                control.startSystemResize(Qt.BottomEdge | Qt.RightEdge)
                            }
                        }
                    }
                }

                Item {
                    id: bottomBorder
                    height: dragHandlerContainer.borderWidth
                    anchors {
                        bottom: parent.bottom
                        left: parent.left
                        right: parent.right
                        leftMargin: dragHandlerContainer.borderWidth
                        rightMargin: dragHandlerContainer.borderWidth
                    }
                    LayoutMirroring.enabled: false

                    Accessible.id: "window.border.bottom"

                    HoverHandler {
                        cursorShape: Qt.SizeVerCursor
                    }
                    DragHandler {
                        target: null
                        dragThreshold: 0
                        onActiveChanged: () => {
                            if (active) {
                                control.startSystemResize(Qt.BottomEdge)
                            }
                        }
                    }
                }

                Item {
                    id: bottomLeftBorder
                    width: dragHandlerContainer.borderWidth
                    height: dragHandlerContainer.borderWidth
                    anchors {
                        bottom: parent.bottom
                        left: parent.left
                    }
                    LayoutMirroring.enabled: false

                    Accessible.id: "window.border.bottom-left"

                    HoverHandler {
                        cursorShape: Qt.SizeBDiagCursor
                    }
                    DragHandler {
                        target: null
                        dragThreshold: 0
                        onActiveChanged: () => {
                            if (active) {
                                control.startSystemResize(Qt.LeftEdge | Qt.BottomEdge)
                            }
                        }
                    }
                }

                Item {
                    id: leftBorder
                    width: dragHandlerContainer.borderWidth
                    anchors {
                        left: parent.left
                        top: parent.top
                        bottom: parent.bottom
                        topMargin: dragHandlerContainer.borderWidth
                        bottomMargin: dragHandlerContainer.borderWidth
                    }
                    LayoutMirroring.enabled: false

                    Accessible.id: "window.border.left"

                    HoverHandler {
                        cursorShape: Qt.SizeHorCursor
                    }
                    DragHandler {
                        target: null
                        dragThreshold: 0
                        onActiveChanged: () => {
                            if (active) {
                                control.startSystemResize(Qt.LeftEdge)
                            }
                        }
                    }
                }
            }
        }

        contentItem: Item {
            id: outerContainer

            layer.enabled: control.useOwnDecoration && !control.isMaximized
            layer.effect: MultiEffect {
                maskSource: bgMaskRect
                maskEnabled: true
                maskThresholdMin: 0.5
                maskSpreadAtMin: 1.0
            }

            Loader {
                id: windowHeaderLoader
                active: control.useOwnDecoration
                z: control.windowHeaderOverlapsContent ? 1 : 0
                height: control.windowHeaderHeight
                anchors {
                    top: parent.top
                    left: parent.left
                    right: parent.right
                }
                sourceComponent: Component {
                    WindowHeader {
                        showMinimizeButton: control.showMinimizeButton
                        showMaximizeButton: control.showMaximizeButton
                    }
                }

                Connections {
                    target: windowHeaderLoader.item
                    function onToggleMaximized() {
                        if (!control.resizable) {
                            return
                        }

                        if (control.isMaximized) {
                            control.showNormal()
                        } else {
                            control.showMaximized()
                        }
                    }
                }
            }

            Item {
                id: innerContainer
                clip: true
                anchors {
                    top: control.windowHeaderOverlapsContent
                         ? parent.top
                         : (control.useOwnDecoration ? windowHeaderLoader.bottom : parent.top)
                    bottom: parent.bottom
                    left: parent.left
                    right: parent.right
                }
            }
        }
    }
}
