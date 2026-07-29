import QtQuick 2.15
import QtQuick.Controls 2.15

ComboBox {
    id: root

    property var recentFilePaths: []
    property string currentFilePath: ""
    property bool dirty: false
    property bool workspaceEnabled: true
    property Item boundaryItem
    readonly property real popupRowHeight: 34
    readonly property color defaultBackgroundColor: "#171E2E"
    readonly property color focusBackgroundColor: "#2E3A54"
    readonly property color activeBorderColor: "#43C997"
    readonly property color currentItemColor: "#18855E"
    readonly property color textColor: "#FFFFFF"

    signal fileSelected(string filePath)
    signal paneActivated()

    enabled: workspaceEnabled
    implicitHeight: 40
    hoverEnabled: true
    model: fileModel
    textRole: "label"
    displayText: (dirty ? "* " : "")
                 + (currentFilePath.length > 0
                    ? currentFilePath
                    : "\u65B0\u6587\u4EF6")

    ListModel {
        id: fileModel
    }

    function pathsEqual(left, right) {
        if (!left || !right)
            return false
        var normalizedLeft = String(left).replace(/\\/g, "/").toLowerCase()
        var normalizedRight = String(right).replace(/\\/g, "/").toLowerCase()
        return normalizedLeft === normalizedRight
    }

    function syncCurrentIndex() {
        var selectedIndex = -1
        for (var index = 0; index < fileModel.count; ++index) {
            if (fileModel.get(index).isCurrent) {
                selectedIndex = index
                break
            }
        }
        currentIndex = selectedIndex
    }

    function rebuildModel() {
        fileModel.clear()
        if (currentFilePath.length === 0) {
            fileModel.append({
                "label": "\u65B0\u6587\u4EF6",
                "filePath": "",
                "isCurrent": true,
                "selectable": false
            })
        }

        var paths = recentFilePaths || []
        for (var index = 0; index < paths.length; ++index) {
            var path = String(paths[index])
            fileModel.append({
                "label": path,
                "filePath": path,
                "isCurrent": pathsEqual(path, currentFilePath),
                "selectable": !pathsEqual(path, currentFilePath)
            })
        }
        syncCurrentIndex()
    }

    function closePopup() {
        popup.close()
    }

    onRecentFilePathsChanged: rebuildModel()
    onCurrentFilePathChanged: rebuildModel()
    onWorkspaceEnabledChanged: {
        if (!workspaceEnabled)
            closePopup()
    }
    onPressedChanged: {
        if (pressed)
            paneActivated()
    }
    onActivated: {
        if (index >= 0 && index < fileModel.count) {
            var entry = fileModel.get(index)
            if (entry.selectable && entry.filePath.length > 0) {
                fileSelected(entry.filePath)
            }
        }
        Qt.callLater(syncCurrentIndex)
    }

    delegate: ItemDelegate {
        width: root.width
        height: root.popupRowHeight
        enabled: selectable
        highlighted: root.highlightedIndex === index

        contentItem: Text {
            text: label
            color: root.textColor
            font.family: "Open Sans"
            font.pixelSize: 18
            font.weight: Font.Normal
            elide: Text.ElideMiddle
            verticalAlignment: Text.AlignVCenter
            leftPadding: 47
            rightPadding: 12
        }

        background: Rectangle {
            color: isCurrent
                   ? root.currentItemColor
                   : (parent.highlighted
                      ? root.focusBackgroundColor
                      : root.defaultBackgroundColor)
            radius: 0
        }
    }

    indicator: Canvas {
        x: root.width - width - 8
        y: 0
        width: 28
        height: root.height

        onPaint: {
            var context = getContext("2d")
            context.reset()
            context.strokeStyle = root.textColor
            context.lineWidth = 1.5
            context.beginPath()
            context.moveTo(7, height / 2 - 3)
            context.lineTo(14, height / 2 + 4)
            context.lineTo(21, height / 2 - 3)
            context.stroke()
        }
    }

    contentItem: Text {
        leftPadding: 47
        rightPadding: 44
        text: root.displayText
        color: root.textColor
        font.family: "Open Sans"
        font.pixelSize: 18
        font.weight: Font.Normal
        elide: Text.ElideMiddle
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        color: root.down || root.popup.visible
               ? root.defaultBackgroundColor
               : (root.hovered || root.visualFocus
                  ? root.focusBackgroundColor
                  : root.defaultBackgroundColor)
        border.width: root.down || root.popup.visible ? 1 : 0
        border.color: root.activeBorderColor
        radius: 0
    }

    popup: Popup {
        id: dropDown
        parent: root.boundaryItem ? root.boundaryItem : root
        x: root.boundaryItem
           ? root.mapToItem(root.boundaryItem, 0, 0).x
           : 0
        y: root.boundaryItem
           ? root.mapToItem(root.boundaryItem, 0, root.height).y
           : root.height
        width: root.width
        height: Math.min(
                    fileList.contentHeight + 2,
                    Math.max(
                        0,
                        (root.boundaryItem
                         ? root.boundaryItem.height
                         : root.height + fileList.contentHeight + 2)
                        - y))
        padding: 1
        closePolicy: Popup.CloseOnEscape
                     | Popup.CloseOnPressOutside
                     | Popup.CloseOnPressOutsideParent

        contentItem: ListView {
            id: fileList
            clip: true
            implicitHeight: contentHeight
            model: root.popup.visible ? root.delegateModel : null
            currentIndex: root.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            ScrollIndicator.vertical: ScrollIndicator {}
        }

        background: Rectangle {
            color: root.defaultBackgroundColor
            border.width: 1
            border.color: root.activeBorderColor
            radius: 0
        }
    }

    Component.onCompleted: rebuildModel()
}
