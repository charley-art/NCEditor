#include "cursor/EditorCursor.h"

#include "document/TextDocumentReader.h"

#include <algorithm>

EditorCursor::EditorCursor(const TextDocumentReader& document, QObject* parent)
    : QObject(parent)
    , m_document(document)
{
}

int EditorCursor::position() const
{
    return m_selection.head;
}

int EditorCursor::line() const { return m_document.lineFromOffset(position()); }
int EditorCursor::column() const { return m_document.columnFromOffset(position()); }

int EditorCursor::anchor() const { return m_selection.anchor; }
int EditorCursor::selectionStart() const { return m_selection.start(); }
int EditorCursor::selectionEnd() const { return m_selection.end(); }

SelectionRange EditorCursor::selection() const
{
    return m_selection;
}

bool EditorCursor::hasSelection() const
{
    return !m_selection.isEmpty();
}

int EditorCursor::preferredColumn() const
{
    return m_preferredColumn;
}

CursorSnapshot EditorCursor::snapshot() const
{
    CursorSnapshot snapshot;
    snapshot.selection = m_selection;
    snapshot.preferredColumn = m_preferredColumn;
    return snapshot;
}

void EditorCursor::setPosition(int offset, SelectionMode mode)
{
    moveToOffset(offset, mode, false);
}

void EditorCursor::setSelection(const SelectionRange& selection)
{
    m_preferredColumn = -1;
    SelectionRange clamped = selection;
    clamped.anchor = clampOffset(clamped.anchor);
    clamped.head = clampOffset(clamped.head);
    applySelection(clamped);
}

void EditorCursor::selectRange(int anchor, int head)
{
    SelectionRange selection;
    selection.anchor = anchor;
    selection.head = head;
    setSelection(selection);
}

void EditorCursor::selectAll()
{
    selectRange(0, m_document.length());
}

void EditorCursor::clearSelection()
{
    setPosition(position());
}

void EditorCursor::notifyDocumentChanged()
{
    SelectionRange clamped = m_selection;
    clamped.anchor = clampOffset(clamped.anchor);
    clamped.head = clampOffset(clamped.head);
    applySelection(clamped);
    emit locationChanged();
}

void EditorCursor::moveLeft(SelectionMode mode)
{
    int target = position();
    if (mode == SelectionMode::Move && hasSelection()) {
        target = m_selection.start();
    } else {
        target = std::max(0, target - 1);
    }
    moveToOffset(target, mode, false);
}

void EditorCursor::moveRight(SelectionMode mode)
{
    int target = position();
    if (mode == SelectionMode::Move && hasSelection()) {
        target = m_selection.end();
    } else {
        target = std::min(m_document.length(), target + 1);
    }
    moveToOffset(target, mode, false);
}

void EditorCursor::moveUp(SelectionMode mode)
{
    moveByLines(-1, mode);
}

void EditorCursor::moveDown(SelectionMode mode)
{
    moveByLines(1, mode);
}

void EditorCursor::moveByLines(int lineDelta, SelectionMode mode)
{
    if (m_document.lineCount() <= 0) {
        return;
    }

    const int currentLine = m_document.lineFromOffset(position());
    if (m_preferredColumn < 0) {
        m_preferredColumn = m_document.columnFromOffset(position());
    }
    const int targetLine = std::max(0, std::min(m_document.lineCount() - 1,
                                                currentLine + lineDelta));
    moveToOffset(m_document.offsetFromLineColumn(targetLine, m_preferredColumn),
                 mode,
                 true);
}

void EditorCursor::moveToLineStart(SelectionMode mode)
{
    const int line = m_document.lineFromOffset(position());
    moveToOffset(m_document.lineStartOffset(line), mode, false);
}

void EditorCursor::moveToLineEnd(SelectionMode mode)
{
    const int line = m_document.lineFromOffset(position());
    moveToOffset(m_document.lineEndOffset(line), mode, false);
}

void EditorCursor::moveToDocumentStart(SelectionMode mode)
{
    moveToOffset(0, mode, false);
}

void EditorCursor::moveToDocumentEnd(SelectionMode mode)
{
    moveToOffset(m_document.length(), mode, false);
}

int EditorCursor::clampOffset(int offset) const
{
    return std::max(0, std::min(offset, m_document.length()));
}

void EditorCursor::applySelection(const SelectionRange& selection)
{
    const SelectionRange before = m_selection;
    m_selection = selection;
    const bool positionChangedValue = before.head != m_selection.head;
    const bool selectionChangedValue = before.anchor != m_selection.anchor
        || before.head != m_selection.head;
    if (selectionChangedValue) {
        if (positionChangedValue) {
            emit positionChanged();
            emit locationChanged();
        }
        emit selectionChanged();
        emit changed();
    }
}

void EditorCursor::moveToOffset(int offset,
                                SelectionMode mode,
                                bool preservePreferredColumn)
{
    if (!preservePreferredColumn) {
        m_preferredColumn = -1;
    }

    SelectionRange next = m_selection;
    const int target = clampOffset(offset);
    if (mode == SelectionMode::Extend) {
        next.head = target;
    } else {
        next.anchor = target;
        next.head = target;
    }
    applySelection(next);
}
