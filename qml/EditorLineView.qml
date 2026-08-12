import QtQuick 2.15
import QtQuick.Controls 2.15

FocusScope {
    id: root

    property var session
    property bool editorActive: false
    property bool selectionMode: false
    property bool dragSelecting: false
    property real lastPointerX: 0
    property real lastPointerY: 0
    property real horizontalOffset: 0
    property real horizontalContentWidth: 0
    property bool horizontalExtentPending: false
    property int editorFontPixelSize: 18
    property int minimumEditorFontPixelSize: 12
    property int maximumEditorFontPixelSize: 32
    property bool pinchActive: false
    property int pinchStartFontPixelSize: 18
    property real fontResizeAnchorY: height / 2
    property bool fontResizeAnchorPending: false
    property bool fontMetricsUpdatePending: false
    readonly property real gutterWidth: 96
    readonly property real editorLineHeight:
        editorFontPixelSize + 12
    readonly property real textViewportWidth:
        Math.max(0, width - gutterWidth)
    readonly property real maximumHorizontalOffset:
        Math.max(0, horizontalContentWidth
                 - textViewportWidth)
    readonly property real horizontalScrollPosition:
        maximumHorizontalOffset > 0
        ? horizontalOffset / maximumHorizontalOffset
        : 0
    readonly property real horizontalScrollSize:
        horizontalContentWidth > 0
        ? Math.min(1, textViewportWidth
                   / horizontalContentWidth)
        : 1

    signal activated()
    signal fontSizeRequested(int pixelSize)

    clip: true

    function updateViewport() {
        if (session && session.lineModel) {
            session.lineModel.setViewportMetrics(
                        height, editorLineHeight)
        }
        scheduleHorizontalExtentUpdate()
    }

    function scheduleFontMetricsUpdate() {
        var anchorY = fontResizeAnchorPending
                ? fontResizeAnchorY
                : height / 2
        fontResizeAnchorPending = false
        fontResizeAnchorY = Math.max(
                    0, Math.min(height, anchorY))
        if (fontMetricsUpdatePending)
            return
        fontMetricsUpdatePending = true
        Qt.callLater(function() {
            fontMetricsUpdatePending = false
            if (session && session.lineModel) {
                session.lineModel.setViewportMetricsAround(
                            height,
                            editorLineHeight,
                            fontResizeAnchorY)
            }
            scheduleHorizontalExtentUpdate()
            Qt.callLater(ensureActiveCursorVisible)
        })
    }

    function requestEditorFontSize(pixelSize, anchorY) {
        var boundedSize = Math.max(
                    minimumEditorFontPixelSize,
                    Math.min(maximumEditorFontPixelSize,
                             Math.round(pixelSize)))
        if (boundedSize === editorFontPixelSize)
            return
        fontResizeAnchorY = Math.max(
                    0, Math.min(height, anchorY))
        fontResizeAnchorPending = true
        fontSizeRequested(boundedSize)
    }

    function setHorizontalScrollPosition(position) {
        if (!session || !session.enabled)
            return
        horizontalOffset = Math.max(
                    0,
                    Math.min(
                        maximumHorizontalOffset,
                        position
                        * maximumHorizontalOffset))
    }

    function scrollHorizontally(delta) {
        if (!session || !session.enabled)
            return
        horizontalOffset = Math.max(
                    0,
                    Math.min(
                        maximumHorizontalOffset,
                        horizontalOffset + delta))
    }

    function scheduleHorizontalExtentUpdate() {
        if (horizontalExtentPending)
            return
        horizontalExtentPending = true
        Qt.callLater(updateHorizontalExtent)
    }

    function updateHorizontalExtent() {
        horizontalExtentPending = false
        var nextWidth = textViewportWidth
        var items = lineList.contentItem.children
        for (var index = 0; index < items.length; ++index) {
            var item = items[index]
            if (typeof item.textContentWidth !== "undefined") {
                nextWidth = Math.max(
                            nextWidth,
                            item.textContentWidth)
            }
        }
        if (activeEditor.visible) {
            nextWidth = Math.max(
                        nextWidth,
                        activeEditor.contentWidth + 24)
        }
        horizontalContentWidth = nextWidth
        horizontalOffset = Math.max(
                    0,
                    Math.min(
                        horizontalOffset,
                        maximumHorizontalOffset))
    }

    function ensureActiveCursorVisible() {
        if (!activeEditor.visible)
            return
        var cursorLeft =
                activeEditor.cursorRectangle.x
        var cursorRight = cursorLeft
                + Math.max(1,
                           activeEditor.cursorRectangle.width)
        var nextOffset = horizontalOffset
        if (cursorLeft < horizontalOffset) {
            nextOffset = cursorLeft
        } else if (cursorRight
                   > horizontalOffset
                     + textViewportWidth) {
            nextOffset = cursorRight
                    - textViewportWidth + 24
        }
        horizontalOffset = Math.max(
                    0,
                    Math.min(
                        maximumHorizontalOffset,
                        nextOffset))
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
        var nextText = session.lineModel.activeLineText
        if (activeEditor.text !== nextText)
            activeEditor.text = nextText
        activeEditor.acceptedText = nextText
        activeEditor.deselect()
        activeEditor.cursorPosition = Math.max(
                    0,
                    Math.min(nextText.length,
                             session.lineModel.currentColumn))
        activeEditor.syncing = false
        scheduleHorizontalExtentUpdate()
        Qt.callLater(ensureActiveCursorVisible)
    }

    function requestEditorFocus() {
        if (session
                && session.enabled
                && editorActive
                && activeEditor.visible) {
            Qt.callLater(activeEditor.forceActiveFocus)
        }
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

    onWidthChanged: {
        updateViewport()
        scheduleHorizontalExtentUpdate()
    }
    onHeightChanged: updateViewport()
    onEditorLineHeightChanged: scheduleFontMetricsUpdate()
    onSessionChanged: {
        horizontalOffset = 0
        horizontalContentWidth = textViewportWidth
        updateViewport()
        Qt.callLater(syncActiveEditor)
    }
    onEditorActiveChanged: {
        if (editorActive)
            requestEditorFocus()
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
            property bool projectedSelectionIncludesNewline:
                model.selectionIncludesNewline
            property var projectedSearchRanges:
                model.searchRanges
            property real textContentWidth:
                displayText.contentWidth + 24

            width: lineList.width
            height: root.editorLineHeight

            onTextContentWidthChanged:
                root.scheduleHorizontalExtentUpdate()
            Component.onCompleted:
                root.scheduleHorizontalExtentUpdate()
            Component.onDestruction:
                root.scheduleHorizontalExtentUpdate()

            function textXAt(column) {
                var fontSizeDependency = root.editorFontPixelSize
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
                        + root.horizontalOffset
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

                Rectangle {
                    objectName: "newlineSelectionHighlight"
                    x: displayText.x
                       + lineDelegate.textXAt(
                           lineDelegate.plainText.length)
                    y: 0
                    width: lineDelegate.projectedSelectionIncludesNewline
                           ? Math.max(
                                 1,
                                 displayText.font.pixelSize * 0.5)
                           : 0
                    height: textViewport.height
                    visible: width > 0
                    color: "#00472E"
                    z: 2
                }

                TextEdit {
                    id: displayText
                    objectName: "displayTextLine"

                    x: -root.horizontalOffset
                    width: Math.max(
                               contentWidth + 24,
                               textViewport.width
                                   + root.horizontalOffset)
                    height: parent.height
                    text: lineDelegate.plainText
                    textFormat: TextEdit.PlainText
                    color: "#FFFFFF"
                    font.family: "Open Sans"
                    font.pixelSize: root.editorFontPixelSize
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
                 && root.session.lineModel.currentLine
                    >= root.session.lineModel.windowStartLine
                 && root.session.lineModel.currentLine
                    < root.session.lineModel.windowStartLine
                       + lineList.count
        x: root.gutterWidth
           - root.horizontalOffset
        y: root.session
           ? (root.session.lineModel.currentLine
              - root.session.lineModel.windowStartLine)
             * root.editorLineHeight
             - root.session.lineModel.contentY
           : 0
        width: Math.max(
                   contentWidth + 24,
                   root.width - root.gutterWidth
                       + root.horizontalOffset)
        height: root.editorLineHeight
        textFormat: TextEdit.PlainText
        color: "#FFFFFF"
        selectionColor: root.session
                        && root.selectionMode
                        ? "#00472E"
                        : "#457ECE"
        selectedTextColor: "#FFFFFF"
        font.family: "Open Sans"
        font.pixelSize: root.editorFontPixelSize
        wrapMode: TextEdit.NoWrap
        selectByMouse: false
        persistentSelection: true
        readOnly: !root.session
                  || !root.session.enabled
        focus: false

        onContentWidthChanged:
            root.scheduleHorizontalExtentUpdate()

        onTextChanged: {
            if (syncing || !root.session)
                return
            var nextText = text
            var nextCursor = cursorPosition
            var replacedSelection = root.session.hasSelection
            if (root.session.submitActiveLineText(
                        acceptedText,
                        nextText,
                        nextCursor)) {
                if (replacedSelection)
                    root.syncActiveEditor()
                else
                    acceptedText = nextText
            } else {
                Qt.callLater(root.syncActiveEditor)
            }
        }

        onCursorPositionChanged: {
            if (!syncing
                    && activeFocus
                    && root.session
                    && !root.session.hasSelection
                    && text === acceptedText) {
                root.session.setCursorAtLineColumn(
                            root.session.lineModel.currentLine,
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

            if (root.session.hasSelection) {
                if (event.key === Qt.Key_Left) {
                    root.session.moveCursorLeft()
                    event.accepted = true
                    return
                }
                if (event.key === Qt.Key_Right) {
                    root.session.moveCursorRight()
                    event.accepted = true
                    return
                }
            }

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

    PinchArea {
        id: pinchArea
        anchors.fill: parent
        z: 3

        pinch.minimumScale: 0.25
        pinch.maximumScale: 4.0

        onPinchStarted: {
            root.activated()
            if (!root.session
                    || !root.session.enabled) {
                pinch.accepted = false
                return
            }
            root.pinchActive = true
            root.dragSelecting = false
            root.pinchStartFontPixelSize =
                    root.editorFontPixelSize
            root.fontResizeAnchorY = pinch.center.y
        }

        onPinchUpdated: {
            root.requestEditorFontSize(
                        root.pinchStartFontPixelSize
                        * pinch.scale,
                        pinch.center.y)
        }

        onPinchFinished: {
            root.pinchActive = false
            root.dragSelecting = false
            if (root.editorActive
                    && activeEditor.visible) {
                root.requestEditorFocus()
            }
        }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            preventStealing: false

            onPressed: {
                if (root.pinchActive)
                    return
                root.activated()
                root.lastPointerX = mouse.x
                root.lastPointerY = mouse.y
                root.dragSelecting =
                        root.session
                        && root.selectionMode
                root.setCursorAtPoint(mouse.x, mouse.y, false)
                Qt.callLater(root.syncActiveEditor)
                root.requestEditorFocus()
            }

            onPositionChanged: {
                if (root.pinchActive)
                    return
                root.lastPointerX = mouse.x
                root.lastPointerY = mouse.y
                if (root.dragSelecting
                        && (mouse.buttons & Qt.LeftButton)) {
                    root.setCursorAtPoint(mouse.x, mouse.y, true)
                }
            }

            onReleased: {
                root.dragSelecting = false
                root.requestEditorFocus()
            }
            onCanceled: root.dragSelecting = false
            onWheel: {
                if (!root.session || !root.session.enabled)
                    return
                root.scrollHorizontally(
                            -wheel.angleDelta.x / 120
                            * root.editorLineHeight * 3)
                root.session.lineModel.scrollByPixels(
                            -wheel.angleDelta.y / 120
                            * root.editorLineHeight * 3)
                wheel.accepted = true
            }
        }
    }

    Timer {
        interval: 35
        repeat: true
        running: root.dragSelecting
                 && (root.lastPointerY < 28
                     || root.lastPointerY > root.height - 28)

        onTriggered: {
            if (!root.session || !root.session.enabled)
                return
            var direction = root.lastPointerY < 28 ? -1 : 1
            root.session.lineModel.scrollByPixels(
                        direction * root.editorLineHeight)
            root.setCursorAtPoint(
                        root.lastPointerX,
                        direction < 0 ? 0 : root.height - 1,
                        true)
        }
    }

    Connections {
        target: root.session
                ? root.session.lineModel
                : null
        ignoreUnknownSignals: true

        function onActiveLineChanged() {
            Qt.callLater(root.syncActiveEditor)
        }

        function onWindowChanged() {
            root.scheduleHorizontalExtentUpdate()
        }
    }

    Component.onCompleted: {
        updateViewport()
        Qt.callLater(syncActiveEditor)
        requestEditorFocus()
    }
}
