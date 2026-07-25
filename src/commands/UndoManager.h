#pragma once

#include "commands/EditCommand.h"

#include <deque>
#include <cstddef>
#include <memory>

class DocumentModel;

class UndoManager {
public:
    EditResult execute(std::unique_ptr<EditCommand> command, DocumentModel& document);
    bool canUndo() const;
    bool canRedo() const;
    EditResult undo(DocumentModel& document);
    EditResult redo(DocumentModel& document);
    EditFootprint nextUndoFootprint(const DocumentModel& document) const;
    EditFootprint nextRedoFootprint(const DocumentModel& document) const;
    void clear();
    std::size_t undoMemoryBytes() const;
    std::size_t redoMemoryBytes() const;
    int undoCommandCount() const;
    int redoCommandCount() const;

private:
    void push(std::unique_ptr<EditCommand> command);
    static std::size_t commandMemory(const std::unique_ptr<EditCommand>& command);
    void clearRedoStack();
    void trimUndoStackToCommandLimit();

private:
    std::deque<std::unique_ptr<EditCommand>> m_undoStack;
    std::deque<std::unique_ptr<EditCommand>> m_redoStack;
    std::size_t m_undoMemoryBytes = 0;
    std::size_t m_redoMemoryBytes = 0;
};
