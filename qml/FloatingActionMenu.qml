import QtQuick 2.15
import QtQuick.Controls 2.15

Rectangle {
    id: root
    property var actions: []
    property Item boundaryItem: parent
    readonly property int actionCount: actions ? actions.length : 0
    readonly property real actionSpacing: 3
    readonly property real horizontalPadding: 12
    readonly property real buttonWidth: actionCount > 0
        ? Math.max(0, Math.min(42,
                              (width - horizontalPadding
                               - Math.max(0, actionCount - 1) * actionSpacing) / actionCount))
        : 0
    readonly property real buttonHeight: Math.max(0, Math.min(42, height - 6))
    readonly property real contentWidth: actionCount > 0
        ? actionCount * buttonWidth + Math.max(0, actionCount - 1) * actionSpacing
        : 0

    width: {
        var idealWidth = actionCount > 0
                ? actionCount * 42 + Math.max(0, actionCount - 1) * actionSpacing + horizontalPadding
                : 48
        return boundaryItem ? Math.max(0, Math.min(idealWidth, boundaryItem.width)) : idealWidth
    }
    height: boundaryItem ? Math.max(0, Math.min(48, boundaryItem.height)) : 48
    radius: 5
    color: "#253044"
    border.color: "#2e3b52"
    z: 20
    clip: true

    Component.onCompleted: clampPosition()
    onWidthChanged: clampPosition()
    onHeightChanged: clampPosition()
    Connections {
        target: root.boundaryItem
        function onWidthChanged() { root.clampPosition() }
        function onHeightChanged() { root.clampPosition() }
    }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: root.actionSpacing

        Repeater {
            model: root.actions
            delegate: ActionButton {
                width: root.buttonWidth
                height: root.buttonHeight
                compact: true
                vertical: true
                action: modelData
                handle: index === root.actions.length - 1
                onPressed: {
                    if (handle) {
                        root._dragStartX = mouse.x
                        root._dragStartY = mouse.y
                    }
                }
                onDragged: {
                    if (handle && mouse.buttons & Qt.LeftButton) {
                        root.x += mouse.x - root._dragStartX
                        root.y += mouse.y - root._dragStartY
                        root.clampPosition()
                    }
                }
            }
        }
    }

    property real _dragStartX: 0
    property real _dragStartY: 0

    function clampPosition() {
        if (!boundaryItem) return
        var maxX = Math.max(0, boundaryItem.width - width)
        var maxY = Math.max(0, boundaryItem.height - height)
        x = Math.max(0, Math.min(x, maxX))
        y = Math.max(0, Math.min(y, maxY))
    }
}
