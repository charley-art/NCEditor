import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Popup {
    id: root
    property var session

    function submitSearch() {
        searchDelay.stop()
        if (session)
            session.findText(queryField.text)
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
                Layout.columnSpan: 2
                Layout.fillWidth: true
                color: "#edf3fb"
                selectByMouse: true
                maximumLength: root.session ? root.session.maximumSearchQueryLength : 65536
                background: Rectangle { color: "#141d2d"; border.color: "#34435d"; radius: 3 }
                onTextChanged: searchDelay.restart()
                Keys.onReturnPressed: {
                    if (searchDelay.running)
                        root.submitSearch()
                    else if (root.session)
                        root.session.findNext()
                }
            }

            Label {
                text: "查找结果：" + (root.session ? root.session.searchSummary : "0/0")
                color: "#b9c4d4"
            }
            Button { text: "上一个"; onClicked: if (root.session) root.session.findPrevious() }
            Button { text: "下一个"; onClicked: if (root.session) root.session.findNext() }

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
                onClicked: if (root.session) root.session.replaceCurrent(queryField.text, replacementField.text)
            }
            Button {
                text: "全部替换"
                visible: replaceCheck.checked
                enabled: root.session ? root.session.canReplaceAll : false
                onClicked: if (root.session) root.session.replaceAll(queryField.text, replacementField.text)
            }

            Label {
                Layout.columnSpan: 3
                Layout.fillWidth: true
                visible: replaceCheck.checked && root.session && root.session.replaceAllStatus.length > 0
                text: root.session ? root.session.replaceAllStatus : ""
                color: root.session && root.session.canReplaceAll ? "#78d7a5" : "#ffbf69"
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }

            Item { Layout.fillWidth: true; visible: !replaceCheck.checked }
            Item { Layout.fillWidth: true; visible: !replaceCheck.checked }
            Button { text: "取消"; onClicked: root.close() }
        }
    }

    onOpened: {
        queryField.forceActiveFocus()
        submitSearch()
    }

    onClosed: {
        searchDelay.stop()
        if (session)
            session.endSearch()
    }
}
