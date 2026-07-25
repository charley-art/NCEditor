import QtQuick 2.15
import QtQuick.Controls 2.15

Rectangle {
    id: root
    property var actions: []

    width: 74
    color: "#202838"

    Flickable {
        anchors.fill: parent
        contentHeight: column.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: column
            width: parent.width
            spacing: 2
            padding: 6

            Repeater {
                model: root.actions
                delegate: ActionButton {
                    width: column.width - 12
                    action: modelData
                    vertical: true
                }
            }
        }
    }
}
