#include "commands/UndoManager.h"

#include "document/DocumentModel.h"
#include "editing/EditorLimits.h"

EditResult UndoManager::apply(EditCommand& command,
                              EditDirection direction,
                              int targetContentStateId,
                              DocumentModel& document)
{
    EditResult result;
    if (!document.applyCommand(command,
                               direction,
                               targetContentStateId,
                               &result.change,
                               &result.errorMessage)) {
        return result;
    }
    result.selection = command.selection(direction);
    result.applied = true;
    return result;
}

EditResult UndoManager::execute(EditCommand command,
                                DocumentModel& document)
{
    if (command.isEmpty()) {
        return {};
    }
    command.m_beforeContentStateId = document.contentStateId();
    EditResult result = apply(
        command, EditDirection::Redo, -1, document);
    if (!result.applied) {
        return result;
    }
    command.m_afterContentStateId = document.contentStateId();
    push(std::move(command));
    return result;
}

void UndoManager::push(EditCommand command)
{
    clearRedoStack();
    if (!m_undoStack.empty()
        && m_undoStack.back().canMergeWith(command)) {
        m_undoStack.back().mergeWith(command);
        trimUndoStackToCommandLimit();
        return;
    }
    m_undoStack.push_back(std::move(command));
    trimUndoStackToCommandLimit();
}

bool UndoManager::canUndo() const
{
    return !m_undoStack.empty();
}

bool UndoManager::canRedo() const
{
    return !m_redoStack.empty();
}

qint64 UndoManager::nextUndoOperationQChars() const
{
    return m_undoStack.empty() ? 0 : m_undoStack.back().operationQChars();
}

qint64 UndoManager::nextRedoOperationQChars() const
{
    return m_redoStack.empty() ? 0 : m_redoStack.back().operationQChars();
}

EditResult UndoManager::undo(DocumentModel& document)
{
    if (m_undoStack.empty()) {
        return {};
    }
    EditCommand& command = m_undoStack.back();
    EditResult result = apply(command,
                              EditDirection::Undo,
                              command.m_beforeContentStateId,
                              document);
    if (!result.applied) {
        return result;
    }
    EditCommand completed = std::move(command);
    m_undoStack.pop_back();
    m_redoStack.push_back(std::move(completed));
    return result;
}

EditResult UndoManager::redo(DocumentModel& document)
{
    if (m_redoStack.empty()) {
        return {};
    }
    EditCommand& command = m_redoStack.back();
    EditResult result = apply(command,
                              EditDirection::Redo,
                              command.m_afterContentStateId,
                              document);
    if (!result.applied) {
        return result;
    }
    EditCommand completed = std::move(command);
    m_redoStack.pop_back();
    m_undoStack.push_back(std::move(completed));
    trimUndoStackToCommandLimit();
    return result;
}

void UndoManager::clear()
{
    m_undoStack.clear();
    m_redoStack.clear();
}

int UndoManager::undoCommandCount() const
{
    return static_cast<int>(m_undoStack.size());
}

int UndoManager::redoCommandCount() const
{
    return static_cast<int>(m_redoStack.size());
}

void UndoManager::clearRedoStack()
{
    m_redoStack.clear();
}

void UndoManager::trimUndoStackToCommandLimit()
{
    while (!m_undoStack.empty()
           && static_cast<int>(m_undoStack.size() + m_redoStack.size())
               > EditorLimits::MaximumUndoCommandCount) {
        m_undoStack.pop_front();
    }
}
