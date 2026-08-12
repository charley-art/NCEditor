import QtQuick 2.15
import QtQuick.Controls 2.15

Item {
    id: root
    property var action
    property bool compact: false
    property bool vertical: true
    property bool handle: false
    signal pressed(var mouse)
    signal dragged(var mouse)

    implicitWidth: compact ? 46 : 64
    implicitHeight: vertical ? 58 : 46
    opacity: action && action.enabled === false ? 0.38 : 1.0

    Rectangle {
        anchors.fill: parent
        radius: 4
        color: mouseArea.pressed || (action && action.checkable && action.checked) ? "#334057" : "transparent"
        border.color: action && action.checkable && action.checked ? "#4ea1ff" : "transparent"
    }

    Column {
        anchors.centerIn: parent
        spacing: 4
        visible: root.vertical

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: iconText(action ? action.iconKey : "")
            color: action && action.checkable && action.checked ? "#7bd6ff" : "#e8eef8"
            font.pixelSize: 20
        }

        Text {
            width: root.width - 8
            horizontalAlignment: Text.AlignHCenter
            text: action ? action.text : ""
            color: "#f2f6fc"
            font.pixelSize: 12
            elide: Text.ElideRight
        }
    }

    Row {
        anchors.centerIn: parent
        spacing: 3
        visible: !root.vertical

        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: iconText(action ? action.iconKey : "")
            color: action && action.checkable && action.checked ? "#7bd6ff" : "#e8eef8"
            font.pixelSize: 19
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: action ? action.text : ""
            color: "#f2f6fc"
            font.pixelSize: 11
            visible: !root.compact
        }
    }

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        enabled: !!root.action && (root.action.enabled !== false || root.handle)
        drag.target: null
        onPressed: root.pressed(mouse)
        onPositionChanged: root.dragged(mouse)
        onClicked: {
            if (!root.handle && root.action && root.action.enabled !== false) {
                root.action.trigger()
            }
        }
    }

    function iconText(key) {
        if (key === "new") return "+"
        if (key === "fontDecrease") return "A-"
        if (key === "fontIncrease") return "A+"
        if (key === "open") return "□"
        if (key === "more") return "▣"
        if (key === "save") return "▤"
        if (key === "saveAs") return "▥"
        if (key === "close") return "×"
        if (key === "run") return "NC"
        if (key === "model") return "▧"
        if (key === "select") return "☷"
        if (key === "copy") return "▤"
        if (key === "cut") return "✂"
        if (key === "paste") return "▣"
        if (key === "delete") return "▥"
        if (key === "undo") return "↶"
        if (key === "redo") return "↷"
        if (key === "find") return "⌕"
        if (key === "handle") return "☰"
        return "·"
    }
}
