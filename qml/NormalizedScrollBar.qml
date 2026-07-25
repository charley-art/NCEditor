import QtQuick 2.15
import QtQuick.Controls 2.15

ScrollBar {
    id: root

    property real normalizedPosition: 0.0
    signal normalizedPositionEdited(real value)

    position: handlePosition(normalizedPosition)

    onPositionChanged: {
        if (pressed) {
            normalizedPositionEdited(normalizedPositionForHandle(position))
        }
    }

    function handlePosition(value) {
        var clampedValue = Math.max(0.0, Math.min(1.0, value))
        return clampedValue * Math.max(0.0, 1.0 - size)
    }

    function normalizedPositionForHandle(value) {
        var maximumHandlePosition = Math.max(0.0, 1.0 - size)
        if (maximumHandlePosition <= 0.0) {
            return 0.0
        }
        return Math.max(0.0, Math.min(1.0, value / maximumHandlePosition))
    }
}
