#include "commands/EditCommand.h"

#include "document/DocumentModel.h"
#include "editing/EditorLimits.h"

#include <algorithm>
#include <limits>

EditCommand EditCommand::replace(const DocumentModel& document,
                                 int offset,
                                 int removedLength,
                                 const QString& insertedText,
                                 const SelectionRange& beforeSelection,
                                 const SelectionRange& afterSelection,
                                 MergeKind mergeKind)
{
    EditCommand command;
    offset = std::max(0, std::min(offset, document.length()));
    removedLength = std::max(
        0, std::min(removedLength, document.length() - offset));
    if (!EditorLimits::interactiveOperationFits(
            removedLength, insertedText.length())) {
        return command;
    }

    TextChange change;
    change.oldPosition = offset;
    change.oldText = document.text(offset, removedLength);
    change.newPosition = offset;
    change.newText = insertedText;
    if (change.oldText == change.newText) {
        return command;
    }

    command.m_changes.append(std::move(change));
    command.m_beforeSelection = beforeSelection;
    command.m_afterSelection = afterSelection;
    command.m_mergeKind = mergeKind;
    return command;
}

EditCommand EditCommand::replaceAll(
    const DocumentModel& document,
    const QVector<QPair<int, int>>& ranges,
    const QString& insertedText,
    const SelectionRange& beforeSelection,
    const SelectionRange& afterSelection)
{
    EditCommand command;
    QVector<QPair<int, int>> normalized;
    normalized.reserve(ranges.size());
    for (const QPair<int, int>& range : ranges) {
        const int offset = std::max(
            0, std::min(range.first, document.length()));
        const int length = std::max(
            0, std::min(range.second, document.length() - offset));
        if (length > 0 || !insertedText.isEmpty()) {
            normalized.append(qMakePair(offset, length));
        }
    }
    std::sort(normalized.begin(), normalized.end(),
              [](const QPair<int, int>& lhs,
                 const QPair<int, int>& rhs) {
        return lhs.first < rhs.first;
    });

    qint64 removedQChars = 0;
    for (const QPair<int, int>& range : normalized) {
        removedQChars += range.second;
    }
    const qint64 insertedQChars =
        static_cast<qint64>(insertedText.length()) * normalized.size();
    if (!EditorLimits::interactiveOperationFits(
            removedQChars, insertedQChars)) {
        return command;
    }

    qint64 delta = 0;
    int previousEnd = -1;
    for (const QPair<int, int>& range : normalized) {
        if (range.first < previousEnd) {
            command.m_changes.clear();
            return command;
        }

        TextChange change;
        change.oldPosition = range.first;
        change.oldText = document.text(range.first, range.second);
        change.newPosition = static_cast<int>(
            static_cast<qint64>(range.first) + delta);
        change.newText = insertedText;
        previousEnd = range.first + range.second;
        delta += insertedText.length() - range.second;
        if (change.oldText != change.newText) {
            command.m_changes.append(std::move(change));
        }
    }

    command.m_beforeSelection = beforeSelection;
    command.m_afterSelection = afterSelection;
    return command;
}

bool EditCommand::isEmpty() const
{
    return m_changes.isEmpty();
}

qint64 EditCommand::operationQChars() const
{
    qint64 total = 0;
    for (const TextChange& change : m_changes) {
        const qint64 amount = static_cast<qint64>(change.oldText.length())
            + change.newText.length();
        if (amount > std::numeric_limits<qint64>::max() - total) {
            return std::numeric_limits<qint64>::max();
        }
        total += amount;
    }
    return total;
}

const SelectionRange& EditCommand::selection(EditDirection direction) const
{
    return direction == EditDirection::Redo
        ? m_afterSelection
        : m_beforeSelection;
}

bool EditCommand::canMergeWith(const EditCommand& next) const
{
    if (m_mergeKind == MergeKind::None
        || m_mergeKind != next.m_mergeKind
        || m_changes.size() != 1
        || next.m_changes.size() != 1
        || operationQChars() + next.operationQChars()
            > EditorLimits::MaximumInteractiveQChars
        || m_afterSelection.cursorOffset()
            != next.m_beforeSelection.cursorOffset()) {
        return false;
    }

    const TextChange& current = m_changes.first();
    const TextChange& following = next.m_changes.first();
    if (m_mergeKind == MergeKind::Typing) {
        return current.oldText.isEmpty()
            && following.oldText.isEmpty()
            && current.newPosition + current.newText.length()
                == following.oldPosition;
    }
    if (!current.newText.isEmpty() || !following.newText.isEmpty()) {
        return false;
    }
    if (m_mergeKind == MergeKind::Backspace) {
        return following.oldPosition + following.oldText.length()
            == current.oldPosition;
    }
    return following.oldPosition == current.oldPosition;
}

void EditCommand::mergeWith(const EditCommand& next)
{
    if (!canMergeWith(next)) {
        return;
    }

    TextChange& current = m_changes.first();
    const TextChange& following = next.m_changes.first();
    if (m_mergeKind == MergeKind::Typing) {
        current.newText += following.newText;
    } else if (m_mergeKind == MergeKind::Backspace) {
        current.oldPosition = following.oldPosition;
        current.newPosition = following.newPosition;
        current.oldText.prepend(following.oldText);
    } else {
        current.oldText += following.oldText;
    }
    m_afterSelection = next.m_afterSelection;
    m_afterContentStateId = next.m_afterContentStateId;
}
