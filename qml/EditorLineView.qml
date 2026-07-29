import QtQuick 2.15
import QtQuick.Controls 2.15

FocusScope {
    id: root

    property var session
    property bool editorActive: false
    property bool dragSelecting: false
    property real lastPointerX: 0
    property real lastPointerY: 0
    readonly property real gutterWidth: 96
    readonly property real editorLineHeight:
        session ? session.lineHeight : 30

    signal activated()
    signal longPressed(real x, real y)

    clip: true

    function updateViewport() {
        if (session)
            session.setViewportGeometry(width, height)
    }

    function delegateAtPoint(x, y) {
        return lineList.itemAt(
                    Math.max(0, Math.min(x, lineList.width - 1)),
                    lineList.contentY
                        + Math.max(0, Math.min(y, lineList.height - 1)))
    }

    function setCursorAtPoint(x, y, extend) {
        if (!session)
            return
        var delegateItem = delegateAtPoint(x, y)
        if (delegateItem) {
            session.setCursorAtLineColumn(
                        delegateItem.documentLine,
                        delegateItem.columnAt(x),
                        extend)
            return
        }

        var row = Math.floor(
                    (lineList.contentY + y)
                    / Math.max(1, editorLineHeight))
        row = Math.max(0, Math.min(lineList.count - 1, row))
        session.setCursorAtLineColumn(
                    session.lineModel.windowStartLine + row,
                    x <= gutterWidth ? 0 : 2147483647,
                    extend)
    }

    function syncActiveEditor() {
        if (!session)
            return
        activeEditor.syncing = true
        var nextText = session.activeLineText
        if (activeEditor.text !== nextText)
            activeEditor.text = nextText
        activeEditor.acceptedText = nextText
        activeEditor.deselect()
        activeEditor.cursorPosition = Math.max(
                    0,
                    Math.min(nextText.length,
                             session.cursorColumn))
        activeEditor.syncing = false
    }

    function isBlockedShiftCommand(key) {
        return key === Qt.Key_Left
                || key === Qt.Key_Right
                || key === Qt.Key_Up
                || key === Qt.Key_Down
                || key === Qt.Key_Home
                || key === Qt.Key_End
                || key === Qt.Key_PageUp
                || key === Qt.Key_PageDown
                || key === Qt.Key_Insert
                || key === Qt.Key_Delete
    }

    onWidthChanged: updateViewport()
    onHeightChanged: updateViewport()
    onSessionChanged: {
        updateViewport()
        Qt.callLater(syncActiveEditor)
    }
    onEditorActiveChanged: {
        if (editorActive && activeEditor.visible)
            activeEditor.forceActiveFocus()
    }

    ListView {
        id: lineList
        objectName: "lineList"

        anchors.fill: parent
        model: root.session ? root.session.lineModel : null
        interactive: false
        clip: true
        cacheBuffer: height
        spacing: 0
        contentY: root.session && root.session.lineModel
                  ? root.session.lineModel.contentY
                  : 0

        delegate: Item {
            id: lineDelegate

            property int documentLine: model.documentLine
            property int lineStartOffset: model.lineStartOffset
            property string plainText: model.plainText
            property int projectedSelectionStart:
                model.selectionStart
            property int projectedSelectionEnd:
                model.selectionEnd
            property var projectedSearchRanges:
                model.searchRanges

            width: lineList.width
            height: root.editorLineHeight

            function textXAt(column) {
                var boundedColumn = Math.max(
                            0,
                            Math.min(displayText.length, column))
                return displayText.positionToRectangle(
                            boundedColumn).x
            }

            function columnAt(viewX) {
                if (viewX <= root.gutterWidth)
                    return 0
                var localX = viewX
                        - root.gutterWidth
                        + (root.session
                           ? root.session.horizontalScrollPixels
                           : 0)
                if (localX >= displayText.contentWidth)
                    return plainText.length
                return Math.max(
                            0,
                            Math.min(
                                plainText.length,
                                displayText.positionAt(
                                    localX,
                                    height / 2)))
            }

            Rectangle {
                anchors.fill: parent
                color: model.currentLine
                       ? "#00472E"
                       : "#0F1623"
            }

            Text {
                x: 8
                width: 52
                height: parent.height
                text: model.lineNumber
                color: "#7B8794"
                horizontalAlignment: Text.AlignRight
                verticalAlignment: Text.AlignVCenter
                font.family: "Open Sans"
                font.pixelSize: 16
            }

            Item {
                x: 64
                y: (parent.height - 24) / 2
                width: 24
                height: 24

                Text {
                    anchors.centerIn: parent
                    visible: model.currentLine
                    text: "\u25B6"
                    color: "#FFFFFF"
                    font.family: "Open Sans"
                    font.pixelSize: 14
                }
            }

            Item {
                id: textViewport

                x: root.gutterWidth
                width: Math.max(0, parent.width - x)
                height: parent.height
                clip: true

                Repeater {
                    model: lineDelegate.projectedSearchRanges

                    delegate: Rectangle {
                        property int rangeStart: modelData.start
                        property int rangeEnd: modelData.end

                        objectName: "searchHighlight"
                        x: displayText.x
                           + lineDelegate.textXAt(rangeStart)
                        y: 0
                        width: Math.max(
                                   0,
                                   lineDelegate.textXAt(rangeEnd)
                                   - lineDelegate.textXAt(rangeStart))
                        height: textViewport.height
                        visible: width > 0
                        color: "#457ECE"
                        z: 1
                    }
                }

                Rectangle {
                    objectName: "selectionHighlight"
                    x: displayText.x
                       + lineDelegate.textXAt(
                           lineDelegate.projectedSelectionStart)
                    y: 0
                    width: Math.max(
                               0,
                               lineDelegate.textXAt(
                                   lineDelegate.projectedSelectionEnd)
                               - lineDelegate.textXAt(
                                   lineDelegate.projectedSelectionStart))
                    height: textViewport.height
                    visible: lineDelegate.projectedSelectionEnd
                             > lineDelegate.projectedSelectionStart
                    color: "#00472E"
                    z: 2
                }

                TextEdit {
                    id: displayText
                    objectName: "displayTextLine"

                    x: -(root.session
                         ? root.session.horizontalScrollPixels
                         : 0)
                    width: Math.max(
                               contentWidth + 24,
                               textViewport.width
                                   + (root.session
                                      ? root.session.horizontalScrollPixels
                                      : 0))
                    height: parent.height
                    text: lineDelegate.plainText
                    textFormat: TextEdit.PlainText
                    color: "#FFFFFF"
                    font.family: "Open Sans"
                    font.pixelSize: 18
                    wrapMode: TextEdit.NoWrap
                    readOnly: true
                    selectByMouse: false
                    activeFocusOnPress: false
                    visible: !(model.currentLine
                               && activeEditor.visible)
                    z: 3
                }
            }
        }
    }

    TextEdit {
        id: activeEditor
        objectName: "activeEditor"

        property bool syncing: false
        property string acceptedText: ""

        z: 2
        visible: !!root.session
                 && root.editorActive
                 && root.session.enabled
                 && !root.session.multiSelectMode
                 && root.session.cursorLine
                    >= root.session.lineModel.windowStartLine
                 && root.session.cursorLine
                    < root.session.lineModel.windowStartLine
                       + lineList.count
        x: root.gutterWidth
           - (root.session
              ? root.session.horizontalScrollPixels
              : 0)
        y: root.session
           ? (root.session.cursorLine
              - root.session.lineModel.windowStartLine)
             * root.editorLineHeight
             - root.session.lineModel.contentY
           : 0
        width: Math.max(
                   contentWidth + 24,
                   root.width - root.gutterWidth
                       + (root.session
                          ? root.session.horizontalScrollPixels
                          : 0))
        height: root.editorLineHeight
        textFormat: TextEdit.PlainText
        color: "#FFFFFF"
        selectionColor: root.session
                        && root.session.multiSelectMode
                        ? "#00472E"
                        : "#457ECE"
        selectedTextColor: "#FFFFFF"
        font.family: "Open Sans"
        font.pixelSize: 18
        wrapMode: TextEdit.NoWrap
        selectByMouse: false
        persistentSelection: true
        focus: visible && root.editorActive

        onTextChanged: {
            if (syncing || !root.session)
                return
            var nextText = text
            var nextCursor = cursorPosition
            if (root.session.applyActiveLineEdit(
                        acceptedText,
                        nextText,
                        nextCursor)) {
                acceptedText = nextText
            } else {
                Qt.callLater(root.syncActiveEditor)
            }
        }

        onCursorPositionChanged: {
            if (!syncing
                    && activeFocus
                    && root.session
                    && text === acceptedText) {
                root.session.setCursorAtLineColumn(
                            root.session.cursorLine,
                            cursorPosition,
                            false)
            }
        }

        Keys.onPressed: {
            if (!root.session || !root.session.enabled) {
                event.accepted = true
                return
            }
            if (event.modifiers
                    & (Qt.ControlModifier
                       | Qt.AltModifier
                       | Qt.MetaModifier)) {
                event.accepted = true
                return
            }
            if ((event.modifiers & Qt.ShiftModifier)
                    && root.isBlockedShiftCommand(event.key)) {
                event.accepted = true
                return
            }
            if (inputMethodComposing)
                return

            switch (event.key) {
            case Qt.Key_Return:
            case Qt.Key_Enter:
                root.session.insertLineBreak()
                event.accepted = true
                break
            case Qt.Key_Up:
                root.session.moveCursorUp()
                event.accepted = true
                break
            case Qt.Key_Down:
                root.session.moveCursorDown()
                event.accepted = true
                break
            case Qt.Key_Home:
                root.session.moveCursorToLineStart()
                event.accepted = true
                break
            case Qt.Key_End:
                root.session.moveCursorToLineEnd()
                event.accepted = true
                break
            case Qt.Key_PageUp:
                root.session.moveCursorPageUp()
                event.accepted = true
                break
            case Qt.Key_PageDown:
                root.session.moveCursorPageDown()
                event.accepted = true
                break
            case Qt.Key_Left:
                if (cursorPosition === 0) {
                    root.session.moveCursorLeft()
                    event.accepted = true
                }
                break
            case Qt.Key_Right:
                if (cursorPosition === text.length) {
                    root.session.moveCursorRight()
                    event.accepted = true
                }
                break
            case Qt.Key_Backspace:
                if (cursorPosition === 0) {
                    root.session.deleteBackward()
                    event.accepted = true
                }
                break
            case Qt.Key_Delete:
                if (cursorPosition === text.length) {
                    root.session.deleteForward()
                    event.accepted = true
                }
                break
            default:
                break
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        z: 3
        acceptedButtons: Qt.LeftButton
        preventStealing: true

        onPressed: {
            root.activated()
            root.forceActiveFocus()
            root.lastPointerX = mouse.x
            root.lastPointerY = mouse.y
            root.dragSelecting =
                    root.session
                    && root.session.multiSelectMode
            root.setCursorAtPoint(mouse.x, mouse.y, false)
            Qt.callLater(root.syncActiveEditor)
        }

        onPositionChanged: {
            root.lastPointerX = mouse.x
            root.lastPointerY = mouse.y
            if (root.dragSelecting
                    && (mouse.buttons & Qt.LeftButton)) {
                root.setCursorAtPoint(mouse.x, mouse.y, true)
            }
        }

        onReleased: root.dragSelecting = false
        onCanceled: root.dragSelecting = false
        onPressAndHold: root.longPressed(mouse.x, mouse.y)

        onWheel: {
            if (!root.session)
                return
            root.session.scrollByPixels(
                        -wheel.angleDelta.x / 120
                            * root.editorLineHeight * 3,
                        -wheel.angleDelta.y / 120
                            * root.editorLineHeight * 3)
            wheel.accepted = true
        }
    }

    Timer {
        interval: 35
        repeat: true
        running: root.dragSelecting
                 && (root.lastPointerY < 28
                     || root.lastPointerY > root.height - 28)

        onTriggered: {
            if (!root.session)
                return
            var direction = root.lastPointerY < 28 ? -1 : 1
            root.session.scrollByPixels(
                        0,
                        direction * root.editorLineHeight)
            root.setCursorAtPoint(
                        root.lastPointerX,
                        direction < 0 ? 0 : root.height - 1,
                        true)
        }
    }

    Connections {
        target: root.session ? root.session : null
        ignoreUnknownSignals: true

        function onActiveLineChanged() {
            Qt.callLater(root.syncActiveEditor)
        }

        function onInteractionEnabledChanged() {
            if (root.session && root.session.enabled
                    && root.editorActive) {
                Qt.callLater(activeEditor.forceActiveFocus)
            }
        }
    }

    Component.onCompleted: {
        updateViewport()
        Qt.callLater(syncActiveEditor)
    }
}
