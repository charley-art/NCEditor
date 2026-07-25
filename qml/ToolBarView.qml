import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Dialogs 1.3
import QtQuick.Layouts 1.15

Rectangle {
    id: root
    height: 44
    color: "#ffffff"
    border.color: "#dfe3e8"

    FileDialog {
        id: openDialog
        title: "Open file"
        selectExisting: true
        selectMultiple: false
        onAccepted: editorWorkspace.openFile(root.localPath(fileUrl))
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        spacing: 8

        ToolButton {
            text: "Open"
            onClicked: openDialog.open()
        }

        ToolButton {
            text: "Save"
            enabled: editorWorkspace.activeIndex >= 0
            onClicked: editorWorkspace.saveActiveSession()
        }

        ToolSeparator {}

        Label {
            text: editorWorkspace.sessionCount + "/4 windows"
            color: "#59636f"
            verticalAlignment: Text.AlignVCenter
        }

        Item {
            Layout.fillWidth: true
        }
    }

    function localPath(fileUrl) {
        var value = String(fileUrl)
        if (value.indexOf("file:///") === 0) return decodeURIComponent(value.substring(8))
        if (value.indexOf("file://") === 0) return decodeURIComponent(value.substring(7))
        return value
    }
}
