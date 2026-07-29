import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Item {
    id: root
    property var editActionsFactory
    signal findRequested()

    Label {
        anchors.centerIn: parent
        visible: editorWorkspace.sessionCount === 0
        text: "Open a file to start editing"
        color: "#7b8794"
        font.pixelSize: 16
    }

    GridLayout {
        anchors.fill: parent
        anchors.margins: 0
        columns: editorWorkspace.sessionCount <= 1 ? 1 : 2
        rowSpacing: 2
        columnSpacing: 2
        visible: editorWorkspace.sessionCount > 0

        Repeater {
            model: editorWorkspace

            delegate: EditorPane {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 260
                Layout.minimumHeight: 180

                sessionObject: model.session
                title: model.fileName
                path: model.filePath
                dirty: model.dirty
                active: model.active
                recentFilePaths: editorWorkspace.recentFilePaths
                workspaceEnabled: editorWorkspace.enabled

                onActivated: editorWorkspace.activeIndex = index
                onCloseRequested: editorWorkspace.closeSession(index)
                onFindRequested: root.findRequested()
                onFileSwitchRequested: {
                    editorWorkspace.switchSessionFile(
                        index, filePath)
                }
            }
        }
    }
}
