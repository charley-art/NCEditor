#pragma once

#include "commands/EditCommand.h"
#include "editing/EditTypes.h"

#include <deque>

class DocumentModel;

class UndoManager {
public:
    EditResult execute(EditCommand command, DocumentModel& document);
    bool canUndo() const;
    bool canRedo() const;
    EditResult undo(DocumentModel& document);
    EditResult redo(DocumentModel& document);
    qint64 nextUndoOperationQChars() const;
    qint64 nextRedoOperationQChars() const;
    void clear();
    int undoCommandCount() const;
    int redoCommandCount() const;

private:
    static EditResult apply(EditCommand& command,
                            EditDirection direction,
                            int targetContentStateId,
                            DocumentModel& document);
    void push(EditCommand command);
    void clearRedoStack();
    void trimUndoStackToCommandLimit();

private:
    std::deque<EditCommand> m_undoStack;
    std::deque<EditCommand> m_redoStack;
};
