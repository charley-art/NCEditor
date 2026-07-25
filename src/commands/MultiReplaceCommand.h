#pragma once

#include "commands/EditCommand.h"
#include "document/TextSlice.h"
#include "state/SelectionRange.h"

#include <QPair>
#include <QString>
#include <QVector>

#include <algorithm>

class MultiReplaceCommand : public EditCommand {
public:
    MultiReplaceCommand(const QVector<QPair<int, int>>& ranges,
                        const QString& replacementText,
                        const SelectionRange& beforeSelection,
                        const SelectionRange& afterSelection)
        : m_ranges(ranges)
        , m_replacementText(replacementText)
        , m_beforeSelection(beforeSelection)
        , m_afterSelection(afterSelection)
    {
        std::sort(m_ranges.begin(), m_ranges.end(), [](const QPair<int, int>& lhs, const QPair<int, int>& rhs) {
            return lhs.first < rhs.first;
        });
    }

    EditResult redo(DocumentModel& document) override;
    EditResult undo(DocumentModel& document) override;
    EditFootprint footprint(EditDirection direction,
                            const DocumentModel& document) const override;
    std::size_t estimatedMemoryBytes() const override;

private:
    QVector<QPair<int, int>> m_ranges;
    QVector<QPair<int, int>> m_currentRanges;
    QVector<TextSlice> m_removedSlices;
    QString m_replacementText;
    SelectionRange m_beforeSelection;
    SelectionRange m_afterSelection;
    int m_beforeContentStateId = -1;
    int m_afterContentStateId = -1;
};

#include "document/DocumentModel.h"

inline EditResult MultiReplaceCommand::redo(DocumentModel& document)
{
    if (m_afterContentStateId >= 0) {
        document.prepareContentState(m_afterContentStateId);
    } else {
        m_beforeContentStateId = document.contentStateId();
    }
    m_removedSlices.resize(m_ranges.size());
    m_currentRanges.clear();
    m_currentRanges.reserve(m_ranges.size());
    int deltaBeforeRange = 0;
    for (int i = 0; i < m_ranges.size(); ++i) {
        const int offset = m_ranges.at(i).first;
        const int length = m_ranges.at(i).second;
        m_removedSlices[i] = document.slice(offset, length);
        m_currentRanges.append(qMakePair(offset + deltaBeforeRange, m_replacementText.length()));
        deltaBeforeRange += m_replacementText.length() - length;
    }
    const DocumentMutationResult mutation = document.replaceRanges(
        m_ranges, m_replacementText);
    if (!mutation.applied) {
        EditResult result;
        result.errorMessage = mutation.errorMessage;
        return result;
    }
    if (m_afterContentStateId < 0) {
        m_afterContentStateId = document.contentStateId();
    }
    EditResult result;
    result.changes = mutation.changes;
    result.suggestedSelection = m_afterSelection;
    result.applied = true;
    result.hasSuggestedSelection = true;
    return result;
}

inline EditResult MultiReplaceCommand::undo(DocumentModel& document)
{
    document.prepareContentState(m_beforeContentStateId);
    EditResult result;
    const DocumentMutationResult mutation = document.replaceRangesWithSlices(
        m_currentRanges, m_removedSlices);
    if (!mutation.applied) {
        result.errorMessage = mutation.errorMessage;
        return result;
    }
    result.changes = mutation.changes;
    result.suggestedSelection = m_beforeSelection;
    result.applied = true;
    result.hasSuggestedSelection = true;
    return result;
}

inline std::size_t MultiReplaceCommand::estimatedMemoryBytes() const
{
    std::size_t bytes = sizeof(MultiReplaceCommand)
        + static_cast<std::size_t>(m_ranges.capacity()) * sizeof(QPair<int, int>)
        + static_cast<std::size_t>(m_currentRanges.capacity()) * sizeof(QPair<int, int>)
        + static_cast<std::size_t>(m_removedSlices.capacity()) * sizeof(TextSlice)
        + static_cast<std::size_t>(m_replacementText.length()) * sizeof(QChar);

    for (const TextSlice& text : m_removedSlices) {
        bytes += text.estimatedMemoryBytes();
    }
    return bytes;
}

inline EditFootprint MultiReplaceCommand::footprint(
    EditDirection direction,
    const DocumentModel& document) const
{
    qint64 removed = 0;
    qint64 removedLineBreaks = 0;
    for (const QPair<int, int>& range : m_ranges) {
        removed += range.second;
        removedLineBreaks += document.lineBreakCount(range.first, range.second);
    }
    const qint64 inserted = static_cast<qint64>(m_replacementText.length())
        * m_ranges.size();
    const qint64 insertedLineBreaks = static_cast<qint64>(
        m_replacementText.count(QLatin1Char('\n'))) * m_ranges.size();
    EditFootprint value;
    value.removedLength = direction == EditDirection::Redo ? removed : inserted;
    value.insertedLength = direction == EditDirection::Redo ? inserted : removed;
    if (direction == EditDirection::Redo) {
        value.removedLineBreaks = removedLineBreaks;
        value.insertedLineBreaks = insertedLineBreaks;
    } else {
        value.removedLineBreaks = insertedLineBreaks;
        qint64 restoredLineBreaks = 0;
        for (const TextSlice& slice : m_removedSlices) {
            restoredLineBreaks += slice.lineBreakCount();
        }
        value.insertedLineBreaks = restoredLineBreaks;
    }
    return value;
}
