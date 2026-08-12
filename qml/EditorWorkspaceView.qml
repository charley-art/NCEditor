import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Item {
    id: root
    property var editActionsFactory
    readonly property int defaultEditorFontPixelSize: 18
    readonly property int minimumEditorFontPixelSize: 12
    readonly property int maximumEditorFontPixelSize: 32
    property int activeEditorFontPixelSize:
        defaultEditorFontPixelSize
    readonly property bool canDecreaseEditorFont:
        editorWorkspace.activeIndex >= 0
        && activeEditorFontPixelSize
           > minimumEditorFontPixelSize
    readonly property bool canIncreaseEditorFont:
        editorWorkspace.activeIndex >= 0
        && activeEditorFontPixelSize
           < maximumEditorFontPixelSize
    signal findRequested()

    function activePane() {
        var index = editorWorkspace.activeIndex
        if (index < 0)
            return null
        return paneRepeater.itemAt(index)
    }

    function decreaseActiveEditorFontSize() {
        var pane = activePane()
        if (pane) {
            pane.adjustEditorFontSize(-2)
            syncActiveEditorFontSize()
        }
    }

    function increaseActiveEditorFontSize() {
        var pane = activePane()
        if (pane) {
            pane.adjustEditorFontSize(2)
            syncActiveEditorFontSize()
        }
    }

    function syncActiveEditorFontSize() {
        var pane = activePane()
        activeEditorFontPixelSize = pane
                ? pane.editorFontPixelSize
                : defaultEditorFontPixelSize
    }

    Connections {
        target: editorWorkspace
        function onActiveIndexChanged() {
            Qt.callLater(root.syncActiveEditorFontSize)
        }
    }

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
            id: paneRepeater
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
                onEditorFontPixelSizeChanged: {
                    if (index === editorWorkspace.activeIndex)
                        root.syncActiveEditorFontSize()
                }
                onFileSwitchRequested: {
                    editorWorkspace.switchSessionFile(
                        index, filePath)
                }
            }
        }
    }

    Component.onCompleted:
        Qt.callLater(syncActiveEditorFontSize)
}
