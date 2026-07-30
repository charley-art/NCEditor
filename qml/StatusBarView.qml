import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Rectangle {
    height: 28
    color: "#0f1623"
    border.color: "#202a3d"

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12

        Label {
            text: editorWorkspace.activeIndex >= 0
                  ? "Active window " + (editorWorkspace.activeIndex + 1)
                  : "No active window"
            color: "#d9e2ef"
        }

        Item {
            Layout.fillWidth: true
        }

        Label {
            visible: editorWorkspace.statusMessage.length > 0
            Layout.maximumWidth: 420
            text: editorWorkspace.statusMessage
            color: "#d9e2ef"
            elide: Text.ElideRight
        }

        ProgressBar {
            visible: editorWorkspace.loading
            Layout.preferredWidth: 120
            from: 0
            to: 1
            value: editorWorkspace.ioProgress
        }

        ToolButton {
            visible: editorWorkspace.canCancelLoading
            text: "×"
            implicitWidth: 26
            implicitHeight: 24
            ToolTip.visible: hovered
            ToolTip.text: "Cancel file operation"
            onClicked: editorWorkspace.cancelFileOperation()
        }

        Label {
            text: editorWorkspace.activeSession
                  ? editorWorkspace.activeSession.lineModel.scrollSummary
                  : ""
            color: "#d9e2ef"
        }

        Label {
            text: editorWorkspace.sessionCount + " open"
            color: "#d9e2ef"
        }
    }
}
