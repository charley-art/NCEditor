import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Popup {
    id: root
    property QtObject findSession: null
    property alias queryText: queryField.text
    property alias replacementText: replacementField.text
    property alias replaceMode: replaceCheck.checked
    property string submittedQuery: ""
    property int pendingCommand: 0
    property bool resettingState: false

    readonly property int previousCommand: 1
    readonly property int nextCommand: 2
    readonly property int replaceCommand: 3
    readonly property int replaceAllCommand: 4

    function submitSearch() {
        searchDelay.stop()
        submittedQuery = queryField.text
        if (findSession)
            findSession.findText(queryField.text)
    }

    function executeCommand(command) {
        if (!findSession)
            return
        if (command === previousCommand)
            findSession.findPrevious()
        else if (command === nextCommand)
            findSession.findNext()
        else if (command === replaceCommand)
            findSession.replaceCurrent(queryField.text, replacementField.text)
        else if (command === replaceAllCommand)
            findSession.replaceAll(queryField.text, replacementField.text)
    }

    function requestCommand(command) {
        if (!findSession)
            return
        if (searchDelay.running
                || submittedQuery !== queryField.text
                || findSession.loading) {
            pendingCommand = command
            if (searchDelay.running
                    || submittedQuery !== queryField.text)
                submitSearch()
            return
        }
        executeCommand(command)
    }

    function resetState() {
        resettingState = true
        searchDelay.stop()
        pendingCommand = 0
        submittedQuery = ""
        queryField.text = ""
        replacementField.text = ""
        replaceCheck.checked = false
        resettingState = false
    }

    modal: false
    focus: true
    width: replaceCheck.checked ? 366 : 366
    height: replaceCheck.checked ? 250 : 190
    closePolicy: Popup.CloseOnEscape
    padding: 0

    Timer {
        id: searchDelay
        interval: 180
        repeat: false
        onTriggered: root.submitSearch()
    }

    background: Rectangle {
        color: "#1c2435"
        border.color: "#00663e"
        radius: 5
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            height: 36
            color: "#005638"
            radius: 5

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                text: "查找"
                color: "#ffffff"
                font.pixelSize: 15
                font.bold: true
            }

            ToolButton {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: "×"
                onClicked: root.close()
            }
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 16
            columns: 3
            columnSpacing: 14
            rowSpacing: 12

            Label { text: "查找内容"; color: "#edf3fb" }
            TextField {
                id: queryField
                objectName: "findQueryField"
                Layout.columnSpan: 2
                Layout.fillWidth: true
                color: "#edf3fb"
                selectByMouse: true
                maximumLength: root.findSession ? root.findSession.maximumSearchQueryLength : 65536
                background: Rectangle { color: "#141d2d"; border.color: "#34435d"; radius: 3 }
                onTextChanged: {
                    if (root.resettingState)
                        return
                    root.pendingCommand = 0
                    searchDelay.restart()
                }
                Keys.onReturnPressed: {
                    root.requestCommand(root.nextCommand)
                }
            }

            Label {
                text: "查找结果：" + (root.findSession ? root.findSession.searchSummary : "0/0")
                color: "#b9c4d4"
            }
            Button {
                text: "上一个"
                enabled: !!root.findSession
                    && root.findSession.active
                    && !root.findSession.loading
                    && root.findSession.searchResultCount > 0
                onClicked: root.requestCommand(root.previousCommand)
            }
            Button {
                text: "下一个"
                enabled: !!root.findSession
                    && root.findSession.active
                    && !root.findSession.loading
                    && root.findSession.searchResultCount > 0
                onClicked: root.requestCommand(root.nextCommand)
            }

            CheckBox {
                id: replaceCheck
                text: "替换"
                checked: false
                Layout.columnSpan: 3
                contentItem: Text { text: replaceCheck.text; color: "#edf3fb"; leftPadding: replaceCheck.indicator.width + 6 }
            }

            Label { text: "替换成"; color: "#edf3fb"; visible: replaceCheck.checked }
            TextField {
                id: replacementField
                Layout.columnSpan: 2
                Layout.fillWidth: true
                visible: replaceCheck.checked
                color: "#edf3fb"
                selectByMouse: true
                background: Rectangle { color: "#141d2d"; border.color: "#34435d"; radius: 3 }
            }

            Item { Layout.fillWidth: true }
            Button {
                text: "替换"
                visible: replaceCheck.checked
                enabled: !!root.findSession
                    && root.findSession.active
                    && !root.findSession.loading
                    && root.findSession.searchResultCount > 0
                onClicked: root.requestCommand(root.replaceCommand)
            }
            Button {
                text: "全部替换"
                visible: replaceCheck.checked
                enabled: !!root.findSession
                    && root.findSession.active
                    && !root.findSession.loading
                    && root.findSession.searchResultCount > 0
                onClicked: root.requestCommand(root.replaceAllCommand)
            }

            Label {
                Layout.columnSpan: 3
                Layout.fillWidth: true
                visible: replaceCheck.checked && root.findSession && root.findSession.replaceAllStatus.length > 0
                text: root.findSession ? root.findSession.replaceAllStatus : ""
                color: "#ffbf69"
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }

            Item { Layout.fillWidth: true; visible: !replaceCheck.checked }
            Item { Layout.fillWidth: true; visible: !replaceCheck.checked }
            Button { text: "取消"; onClicked: root.close() }
        }
    }

    onOpened: {
        pendingCommand = 0
        submittedQuery = ""
        queryField.forceActiveFocus()
        submitSearch()
    }

    onClosed: {
        resetState()
        if (findSession)
            findSession.end()
    }

    Connections {
        target: root.findSession
        function onSearchChanged() {
            if (!root.findSession
                    || root.pendingCommand === 0
                    || root.findSession.loading
                    || root.submittedQuery !== queryField.text)
                return
            var command = root.pendingCommand
            root.pendingCommand = 0
            root.executeCommand(command)
        }
        function onCloseRequested() {
            if (root.visible)
                root.close()
        }
    }
}
