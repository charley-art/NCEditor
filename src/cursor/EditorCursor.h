#pragma once

#include "state/SelectionRange.h"

#include <QObject>

class TextDocumentReader;

enum class SelectionMode {
    Move,
    Extend
};

struct CursorSnapshot {
    SelectionRange selection;
    int preferredColumn = -1;
};

class EditorCursor : public QObject {
    Q_OBJECT
    Q_PROPERTY(int position READ position NOTIFY positionChanged)
    Q_PROPERTY(int line READ line NOTIFY locationChanged)
    Q_PROPERTY(int column READ column NOTIFY locationChanged)
    Q_PROPERTY(int anchor READ anchor NOTIFY selectionChanged)
    Q_PROPERTY(int selectionStart READ selectionStart NOTIFY selectionChanged)
    Q_PROPERTY(int selectionEnd READ selectionEnd NOTIFY selectionChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)

public:
    explicit EditorCursor(const TextDocumentReader& document, QObject* parent = nullptr);

    int position() const;
    int line() const;
    int column() const;
    int anchor() const;
    int selectionStart() const;
    int selectionEnd() const;
    SelectionRange selection() const;
    bool hasSelection() const;
    int preferredColumn() const;
    CursorSnapshot snapshot() const;

    void setPosition(int offset, SelectionMode mode = SelectionMode::Move);
    void setSelection(const SelectionRange& selection);
    void selectRange(int anchor, int head);
    void selectAll();
    void clearSelection();
    void notifyDocumentChanged();

    void moveLeft(SelectionMode mode = SelectionMode::Move);
    void moveRight(SelectionMode mode = SelectionMode::Move);
    void moveUp(SelectionMode mode = SelectionMode::Move);
    void moveDown(SelectionMode mode = SelectionMode::Move);
    void moveByLines(int lineDelta, SelectionMode mode = SelectionMode::Move);
    void moveToLineStart(SelectionMode mode = SelectionMode::Move);
    void moveToLineEnd(SelectionMode mode = SelectionMode::Move);
    void moveToDocumentStart(SelectionMode mode = SelectionMode::Move);
    void moveToDocumentEnd(SelectionMode mode = SelectionMode::Move);

signals:
    void positionChanged();
    void locationChanged();
    void selectionChanged();
    void changed();

private:
    int clampOffset(int offset) const;
    void applySelection(const SelectionRange& selection);
    void moveToOffset(int offset, SelectionMode mode, bool preservePreferredColumn);

private:
    const TextDocumentReader& m_document;
    SelectionRange m_selection;
    int m_preferredColumn = -1;
};
