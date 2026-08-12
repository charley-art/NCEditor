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
    property bool saveAsForPendingAction: false
    property int editorFontPixelSize: 18
    readonly property int minimumEditorFontPixelSize: 12
    readonly property int maximumEditorFontPixelSize: 32

    function setEditorFontPixelSize(pixelSize) {
        editorFontPixelSize = Math.max(
                    minimumEditorFontPixelSize,
                    Math.min(maximumEditorFontPixelSize,
                             Math.round(pixelSize)))
    }

    function increaseEditorFontSize() {
        setEditorFontPixelSize(editorFontPixelSize + 2)
    }

    function decreaseEditorFontSize() {
        setEditorFontPixelSize(editorFontPixelSize - 2)
    }

    FileDialog {
        id: openDialog
        property bool additional: false
        title: "Open file"
        selectExisting: true
        selectMultiple: false
        onAccepted: {
            var path = window.localPath(fileUrl)
            if (additional)
                editorWorkspace.openAdditionalFile(path)
            else
                editorWorkspace.openFile(path)
        }
    }

    FileDialog {
        id: saveAsDialog
        title: "Save file as"
        selectExisting: false
        selectMultiple: false
        nameFilters: ["NC files (*.nc)", "All files (*)"]
        onAccepted: {
            if (window.saveAsForPendingAction) {
                var accepted =
                    editorWorkspace.savePendingSessionActionAs(
                        window.localPath(fileUrl))
                if (!accepted) {
                    Qt.callLater(function() {
                        saveAsDialog.open()
                    })
                    return
                }
            } else {
                editorWorkspace.saveActiveSessionAs(window.localPath(fileUrl))
            }
            window.saveAsForPendingAction = false
        }
        onRejected: {
            if (window.saveAsForPendingAction)
                editorWorkspace.cancelPendingSessionAction()
            window.saveAsForPendingAction = false
        }
    }

    Controls.Dialog {
        id: unsavedChangesDialog
        property bool requiresSaveAs: false
        property string titleName: ""
        property string actionDescription: ""
        modal: true
        focus: true
        title: "Unsaved changes"
        width: 380
        closePolicy: Controls.Popup.NoAutoClose

        contentItem: Label {
            text: "Save changes to " + unsavedChangesDialog.titleName
                  + " before " + unsavedChangesDialog.actionDescription + "?"
            color: "#e7edf7"
            wrapMode: Text.Wrap
            padding: 12
        }

        footer: RowLayout {
            spacing: 8
            Item { Layout.fillWidth: true }
            Button {
                text: "Save"
                onClicked: {
                    var needsPath = unsavedChangesDialog.requiresSaveAs
                    unsavedChangesDialog.close()
                    if (needsPath) {
                        window.saveAsForPendingAction = true
                        saveAsDialog.open()
                    } else {
                        editorWorkspace.savePendingSessionAction()
                    }
                }
            }
            Button {
                text: "Discard"
                onClicked: {
                    unsavedChangesDialog.close()
                    editorWorkspace.discardPendingSessionAction()
                }
            }
            Button {
                text: "Cancel"
                onClicked: {
                    unsavedChangesDialog.close()
                    editorWorkspace.cancelPendingSessionAction()
                }
            }
        }
    }

    QtObject {
        id: newAction
        property string text: "新建"
        property string iconKey: "new"
        property bool enabled: !editorWorkspace.loading
        property bool checkable: false
        property bool checked: false
        function trigger() { editorWorkspace.createNewDocument() }
    }
    QtObject {
        id: openAction
        property string text: "打开"
        property string iconKey: "open"
        property bool enabled: !editorWorkspace.loading
        property bool checkable: false
        property bool checked: false
        function trigger() {
            openDialog.additional = false
            openDialog.open()
        }
    }
    QtObject {
        id: openMoreAction
        property string text: "打开更多"
        property string iconKey: "more"
        property bool enabled: !editorWorkspace.loading && editorWorkspace.sessionCount < 4
        property bool checkable: false
        property bool checked: false
        function trigger() {
            openDialog.additional = true
            openDialog.open()
        }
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
               else {
                window.saveAsForPendingAction = false
                saveAsDialog.open()
            }
        }
    }
    QtObject {
        id: saveAsAction
        property string text: "另存为"
        property string iconKey: "saveAs"
        property bool enabled: editorWorkspace.activeIndex >= 0 && !editorWorkspace.loading
        property bool checkable: false
        property bool checked: false
        function trigger() {
            window.saveAsForPendingAction = false
            saveAsDialog.open()
        }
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
        id: decreaseFontAction
        property string text: "缩小"
        property string iconKey: "fontDecrease"
        property bool enabled: editorWorkspace.activeIndex >= 0
                               && editorWorkspace.enabled
                               && window.editorFontPixelSize
                                  > window.minimumEditorFontPixelSize
        property bool checkable: false
        property bool checked: false
        function trigger() { window.decreaseEditorFontSize() }
    }
    QtObject {
        id: increaseFontAction
        property string text: "放大"
        property string iconKey: "fontIncrease"
        property bool enabled: editorWorkspace.activeIndex >= 0
                               && editorWorkspace.enabled
                               && window.editorFontPixelSize
                                  < window.maximumEditorFontPixelSize
        property bool checkable: false
        property bool checked: false
        function trigger() { window.increaseEditorFontSize() }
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

    property var sideActions: [newAction, openAction, openMoreAction, saveAction, saveAsAction, closeAction, decreaseFontAction, increaseFontAction, runAction, modelAction]

    Connections {
        target: editorWorkspace
        function onPendingSessionActionConfirmationRequested(fileName, requiresSaveAs, actionDescription) {
            unsavedChangesDialog.titleName = fileName
            unsavedChangesDialog.requiresSaveAs = requiresSaveAs
            unsavedChangesDialog.actionDescription = actionDescription
            unsavedChangesDialog.open()
        }
        function onLoadingChanged() {
            if (editorWorkspace.loading && findDialog.visible)
                findDialog.close()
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
                editorFontPixelSize: window.editorFontPixelSize
                minimumEditorFontPixelSize:
                    window.minimumEditorFontPixelSize
                maximumEditorFontPixelSize:
                    window.maximumEditorFontPixelSize
                onEditorFontSizeRequested:
                    window.setEditorFontPixelSize(pixelSize)
                onFindRequested: {
                    if (editorWorkspace.beginFind())
                        findDialog.open()
                }
            }

            StatusBarView {
                Layout.fillWidth: true
            }
        }
    }

    FindReplaceDialog {
        id: findDialog
        findSession: editorWorkspace.currentFindSession
        parent: Overlay.overlay
        x: Math.max(82, (window.width - width) / 2)
        y: 36
    }

    onActiveSessionChanged: {
        if (findDialog.visible)
            findDialog.close()
    }

    function localPath(fileUrl) {
        var value = String(fileUrl)
        if (value.indexOf("file:///") === 0) return decodeURIComponent(value.substring(8))
        if (value.indexOf("file://") === 0) return decodeURIComponent(value.substring(7))
        return value
    }
}
