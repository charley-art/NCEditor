import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: root
    property var sessionObject
    property string title
    property string path
    property bool dirty: false
    property bool active: false
    property var recentFilePaths: []
    property bool workspaceEnabled: true
    property bool selectionMode: false
    property int editorFontPixelSize: 18
    readonly property int minimumEditorFontPixelSize: 12
    readonly property int maximumEditorFontPixelSize: 32
    readonly property real headerHeight: 40

    signal activated()
    signal closeRequested()
    signal findRequested()
    signal fileSwitchRequested(string filePath)

    function setEditorFontPixelSize(pixelSize) {
        editorFontPixelSize = Math.max(
                    minimumEditorFontPixelSize,
                    Math.min(maximumEditorFontPixelSize,
                             Math.round(pixelSize)))
    }

    function adjustEditorFontSize(delta) {
        setEditorFontPixelSize(editorFontPixelSize + delta)
    }

    color: "#0f1623"
    border.color: active ? "#101724" : "#050914"
    border.width: active ? 2 : 1
    radius: 0
    clip: true

    QtObject {
        id: selectAction
        property string text: "选择"
        property string iconKey: "select"
        property bool enabled: !!root.sessionObject && root.sessionObject.enabled
        property bool checkable: true
        property bool checked: root.selectionMode
        function trigger() {
            if (!root.sessionObject)
                return
            root.selectionMode = !root.selectionMode
            if (!root.selectionMode)
                root.sessionObject.clearSelection()
        }
    }
    QtObject {
        id: copyAction
        property string text: "复制"
        property string iconKey: "copy"
        property bool enabled: !!root.sessionObject && root.sessionObject.enabled
        property bool checkable: false
        property bool checked: false
        function trigger() { if (root.sessionObject) root.sessionObject.copySelection() }
    }
    QtObject {
        id: cutAction
        property string text: "剪切"
        property string iconKey: "cut"
        property bool enabled: !!root.sessionObject && root.sessionObject.enabled
        property bool checkable: false
        property bool checked: false
        function trigger() { if (root.sessionObject) root.sessionObject.cutSelection() }
    }
    QtObject {
        id: pasteAction
        property string text: "粘贴"
        property string iconKey: "paste"
        property bool enabled: !!root.sessionObject && root.sessionObject.enabled
        property bool checkable: false
        property bool checked: false
        function trigger() { if (root.sessionObject) root.sessionObject.paste() }
    }
    QtObject {
        id: deleteAction
        property string text: "删除"
        property string iconKey: "delete"
        property bool enabled: !!root.sessionObject && root.sessionObject.enabled
        property bool checkable: false
        property bool checked: false
        function trigger() { if (root.sessionObject) root.sessionObject.deleteSelection() }
    }
    QtObject {
        id: undoAction
        property string text: "撤销"
        property string iconKey: "undo"
        property bool enabled: !!root.sessionObject && root.sessionObject.enabled
        property bool checkable: false
        property bool checked: false
        function trigger() { if (root.sessionObject) root.sessionObject.undo() }
    }
    QtObject {
        id: redoAction
        property string text: "恢复"
        property string iconKey: "redo"
        property bool enabled: !!root.sessionObject && root.sessionObject.enabled
        property bool checkable: false
        property bool checked: false
        function trigger() { if (root.sessionObject) root.sessionObject.redo() }
    }
    QtObject {
        id: findAction
        property string text: "查找"
        property string iconKey: "find"
        property bool enabled: !!root.sessionObject && root.sessionObject.enabled
        property bool checkable: false
        property bool checked: false
        function trigger() { if (root.sessionObject) root.findRequested() }
    }
    property var editActions: [selectAction, copyAction, cutAction, pasteAction, deleteAction, undoAction, redoAction, findAction]

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RecentFileComboBox {
            id: recentFileSelector
            Layout.fillWidth: true
            Layout.preferredHeight: root.headerHeight
            currentFilePath: root.path
            dirty: root.dirty
            recentFilePaths: root.recentFilePaths
            workspaceEnabled: root.workspaceEnabled
            boundaryItem: root
            onPaneActivated: root.activated()
            onFileSelected: {
                root.fileSwitchRequested(filePath)
            }
        }

        EditorLineView {
            id: editorView
            Layout.fillWidth: true
            Layout.fillHeight: true
            session: root.sessionObject
            editorActive: root.active
            selectionMode: root.selectionMode
            editorFontPixelSize: root.editorFontPixelSize
            minimumEditorFontPixelSize:
                root.minimumEditorFontPixelSize
            maximumEditorFontPixelSize:
                root.maximumEditorFontPixelSize
            onActivated: {
                root.activated()
            }
            onFontSizeRequested:
                root.setEditorFontPixelSize(pixelSize)
        }
    }

    NormalizedScrollBar {
        id: verticalScrollBar
        orientation: Qt.Vertical
        anchors.top: parent.top
        anchors.topMargin: root.headerHeight
        anchors.bottom: parent.bottom
        anchors.bottomMargin: horizontalScrollBar.visible ? horizontalScrollBar.height : 0
        anchors.right: parent.right
        width: 10
        visible: !!root.sessionObject
                 && root.sessionObject.lineModel.verticalScrollSize < 0.999
        policy: ScrollBar.AlwaysOn
        active: true
        size: root.sessionObject
              ? Math.max(
                    0.04,
                    root.sessionObject.lineModel.verticalScrollSize)
              : 1
        normalizedPosition: root.sessionObject
                            ? root.sessionObject.lineModel.verticalScrollPosition
                            : 0
        onNormalizedPositionEdited: {
            if (root.sessionObject
                    && root.sessionObject.enabled) {
                root.sessionObject.lineModel.verticalScrollPosition = value
            }
        }
    }


    NormalizedScrollBar {
        id: horizontalScrollBar
        orientation: Qt.Horizontal
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.rightMargin: verticalScrollBar.visible ? verticalScrollBar.width : 0
        anchors.bottom: parent.bottom
        height: 10
        visible: !!root.sessionObject
                 && editorView.horizontalScrollSize < 0.999
        policy: ScrollBar.AlwaysOn
        active: true
        size: root.sessionObject
              ? Math.max(0.04, editorView.horizontalScrollSize)
              : 1
        normalizedPosition: root.sessionObject
                            ? editorView.horizontalScrollPosition
                            : 0
        onNormalizedPositionEdited: {
            if (root.sessionObject
                    && root.sessionObject.enabled) {
                editorView.setHorizontalScrollPosition(value)
            }
        }
    }

    FloatingActionMenu {
        id: floatingMenu
        actions: root.editActions
        boundaryItem: root
        visible: !!root.sessionObject
                 && root.height > root.headerHeight
        x: Math.max(0, (root.width - width) / 2)
        y: Math.max(
               0,
               Math.min(
                   root.height - height,
                   Math.max(root.headerHeight,
                            root.height - height - 18)))
    }

    onActiveChanged: {
        if (!active) {
            root.selectionMode = false
            if (root.sessionObject)
                root.sessionObject.clearSelection()
            recentFileSelector.closePopup()
        }
    }

    onSessionObjectChanged: {
        selectionMode = false
        if (sessionObject)
            sessionObject.clearSelection()
    }
}
