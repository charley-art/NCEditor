#include "commands/UndoManager.h"

#include "commands/EditCommand.h"
#include "editing/EditorLimits.h"

EditResult UndoManager::execute(std::unique_ptr<EditCommand> command,
                                DocumentModel& document)
{
    if (!command) {
        return {};
    }
    EditResult result = command->redo(document);
    if (!result.applied) {
        return result;
    }
    push(std::move(command));
    result.historyChanged = true;
    return result;
}

void UndoManager::push(std::unique_ptr<EditCommand> command)
{
    if (!command) {
        return;
    }
    clearRedoStack();
    if (!m_undoStack.empty() && m_undoStack.back()->canMergeWith(*command)) {
        m_undoMemoryBytes -= commandMemory(m_undoStack.back());
        m_undoStack.back()->mergeWith(*command);
        m_undoMemoryBytes += commandMemory(m_undoStack.back());
        trimUndoStackToCommandLimit();
        return;
    }
    m_undoMemoryBytes += commandMemory(command);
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

EditFootprint UndoManager::nextUndoFootprint(const DocumentModel& document) const
{
    return m_undoStack.empty()
        ? EditFootprint()
        : m_undoStack.back()->footprint(EditDirection::Undo, document);
}

EditFootprint UndoManager::nextRedoFootprint(const DocumentModel& document) const
{
    return m_redoStack.empty()
        ? EditFootprint()
        : m_redoStack.back()->footprint(EditDirection::Redo, document);
}

EditResult UndoManager::undo(DocumentModel& document)
{
    if (m_undoStack.empty()) {
        return {};
    }
    m_undoMemoryBytes -= commandMemory(m_undoStack.back());
    auto command = std::move(m_undoStack.back());
    m_undoStack.pop_back();
    EditResult result = command->undo(document);
    if (!result.applied) {
        m_undoStack.push_back(std::move(command));
        m_undoMemoryBytes += commandMemory(m_undoStack.back());
        return result;
    }
    m_redoMemoryBytes += commandMemory(command);
    m_redoStack.push_back(std::move(command));
    result.historyChanged = true;
    return result;
}

EditResult UndoManager::redo(DocumentModel& document)
{
    if (m_redoStack.empty()) {
        return {};
    }
    m_redoMemoryBytes -= commandMemory(m_redoStack.back());
    auto command = std::move(m_redoStack.back());
    m_redoStack.pop_back();
    EditResult result = command->redo(document);
    if (!result.applied) {
        m_redoStack.push_back(std::move(command));
        m_redoMemoryBytes += commandMemory(m_redoStack.back());
        return result;
    }
    m_undoMemoryBytes += commandMemory(command);
    m_undoStack.push_back(std::move(command));
    trimUndoStackToCommandLimit();
    result.historyChanged = true;
    return result;
}

void UndoManager::clear()
{
    m_undoStack.clear();
    m_redoStack.clear();
    m_undoMemoryBytes = 0;
    m_redoMemoryBytes = 0;
}

std::size_t UndoManager::undoMemoryBytes() const
{
    return m_undoMemoryBytes;
}

std::size_t UndoManager::redoMemoryBytes() const
{
    return m_redoMemoryBytes;
}

int UndoManager::undoCommandCount() const
{
    return static_cast<int>(m_undoStack.size());
}

int UndoManager::redoCommandCount() const
{
    return static_cast<int>(m_redoStack.size());
}

std::size_t UndoManager::commandMemory(const std::unique_ptr<EditCommand>& command)
{
    return command ? command->estimatedMemoryBytes() : 0;
}

void UndoManager::clearRedoStack()
{
    m_redoStack.clear();
    m_redoMemoryBytes = 0;
}

void UndoManager::trimUndoStackToCommandLimit()
{
    while (!m_undoStack.empty()
           && static_cast<int>(m_undoStack.size() + m_redoStack.size())
               > EditorLimits::MaximumUndoCommandCount) {
        m_undoMemoryBytes -= commandMemory(m_undoStack.front());
        m_undoStack.pop_front();
    }
}
