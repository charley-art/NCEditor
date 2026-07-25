import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Controls 2.15 as Controls
import QtQuick.Dialogs 1.3
import QtQuick.Layouts 1.15

ApplicationWindow {
    id: window
    width: 1180
    height: 760
    visible: true
    title: "BigNC File Editor"
    color: "#080d18"

    property var activeSession: editorWorkspace.activeSession
    property int pendingSaveAsCloseIndex: -1

    FileDialog {
        id: openDialog
        title: "Open file"
        selectExisting: true
        selectMultiple: false
        onAccepted: editorWorkspace.openFile(window.localPath(fileUrl))
    }

    FileDialog {
        id: saveAsDialog
        title: "Save file as"
        selectExisting: false
        selectMultiple: false
        nameFilters: ["NC files (*.nc)", "All files (*)"]
        onAccepted: {
            if (window.pendingSaveAsCloseIndex >= 0)
                editorWorkspace.saveSessionAsAndClose(window.pendingSaveAsCloseIndex, window.localPath(fileUrl))
            else
                editorWorkspace.saveActiveSessionAs(window.localPath(fileUrl))
            window.pendingSaveAsCloseIndex = -1
        }
        onRejected: {
            window.pendingSaveAsCloseIndex = -1
        }
    }

    Controls.Dialog {
        id: closeDialog
        property int sessionIndex: -1
        property bool requiresSaveAs: false
        modal: true
        focus: true
        title: "Unsaved changes"
        width: 380
        closePolicy: Controls.Popup.NoAutoClose

        contentItem: Label {
            text: "Save changes to " + closeDialog.titleName + " before closing?"
            color: "#e7edf7"
            wrapMode: Text.Wrap
            padding: 12
        }
        property string titleName: ""

        footer: RowLayout {
            spacing: 8
            Item { Layout.fillWidth: true }
            Button {
                text: "Save"
                onClicked: {
                    var index = closeDialog.sessionIndex
                    var needsPath = closeDialog.requiresSaveAs
                    closeDialog.close()
                    if (needsPath) {
                        window.pendingSaveAsCloseIndex = index
                        saveAsDialog.open()
                    } else {
                        editorWorkspace.saveAndCloseSession(index)
                    }
                }
            }
            Button {
                text: "Discard"
                onClicked: {
                    var index = closeDialog.sessionIndex
                    closeDialog.close()
                    editorWorkspace.discardAndCloseSession(index)
                }
            }
            Button {
                text: "Cancel"
                onClicked: {
                    closeDialog.close()
                }
            }
        }
    }

    QtObject {
        id: newAction
        property string text: "新建"
        property string iconKey: "new"
        property bool enabled: !editorWorkspace.loading && editorWorkspace.sessionCount < 4
        property bool checkable: false
        property bool checked: false
        function trigger() { editorWorkspace.createNewDocument() }
    }
    QtObject {
        id: openAction
        property string text: "打开"
        property string iconKey: "open"
        property bool enabled: !editorWorkspace.loading && editorWorkspace.sessionCount < 4
        property bool checkable: false
        property bool checked: false
        function trigger() { openDialog.open() }
    }
    QtObject {
        id: openMoreAction
        property string text: "打开更多"
        property string iconKey: "more"
        property bool enabled: !editorWorkspace.loading && editorWorkspace.sessionCount < 4
        property bool checkable: false
        property bool checked: false
        function trigger() { openDialog.open() }
    }
    QtObject {
        id: saveAction
        property string text: "保存"
        property string iconKey: "save"
        property bool enabled: editorWorkspace.activeIndex >= 0 && !editorWorkspace.loading
        property bool checkable: false
        property bool checked: false
        function trigger() {
            if (window.activeSession && window.activeSession.filePath.length > 0)
                editorWorkspace.saveActiveSession()
            else
                saveAsDialog.open()
        }
    }
    QtObject {
        id: saveAsAction
        property string text: "另存为"
        property string iconKey: "saveAs"
        property bool enabled: editorWorkspace.activeIndex >= 0 && !editorWorkspace.loading
        property bool checkable: false
        property bool checked: false
        function trigger() { saveAsDialog.open() }
    }
    QtObject {
        id: closeAction
        property string text: "关闭"
        property string iconKey: "close"
        property bool enabled: editorWorkspace.activeIndex >= 0
        property bool checkable: false
        property bool checked: false
        function trigger() { editorWorkspace.closeSession(editorWorkspace.activeIndex) }
    }
    QtObject {
        id: runAction
        property string text: "执行"
        property string iconKey: "run"
        property bool enabled: editorWorkspace.activeIndex >= 0
        property bool checkable: false
        property bool checked: false
        function trigger() {}
    }
    QtObject {
        id: modelAction
        property string text: "模型设计"
        property string iconKey: "model"
        property bool enabled: true
        property bool checkable: false
        property bool checked: false
        function trigger() {}
    }

    property var sideActions: [newAction, openAction, openMoreAction, saveAction, saveAsAction, closeAction, runAction, modelAction]

    Connections {
        target: editorWorkspace
        function onCloseConfirmationRequested(index, fileName, requiresSaveAs) {
            closeDialog.sessionIndex = index
            closeDialog.titleName = fileName
            closeDialog.requiresSaveAs = requiresSaveAs
            closeDialog.open()
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        SideActionBar {
            Layout.fillHeight: true
            actions: window.sideActions
            enabled: editorWorkspace.enabled
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            EditorWorkspaceView {
                id: workspaceView
                Layout.fillWidth: true
                Layout.fillHeight: true
                onFindRequested: function(session) {
                    if (session === window.activeSession) {
                        findDialog.session = session
                        findDialog.open()
                    }
                }
            }

            StatusBarView {
                Layout.fillWidth: true
            }
        }
    }

    FindReplaceDialog {
        id: findDialog
        parent: Overlay.overlay
        x: Math.max(82, (window.width - width) / 2)
        y: 36
    }

    onActiveSessionChanged: {
        if (findDialog.visible && findDialog.session !== activeSession)
            findDialog.close()
    }

    function localPath(fileUrl) {
        var value = String(fileUrl)
        if (value.indexOf("file:///") === 0) return decodeURIComponent(value.substring(8))
        if (value.indexOf("file://") === 0) return decodeURIComponent(value.substring(7))
        return value
    }
}
