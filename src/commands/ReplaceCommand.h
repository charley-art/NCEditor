#pragma once

#include "commands/EditCommand.h"
#include "document/TextSlice.h"
#include "editing/EditorLimits.h"
#include "state/SelectionRange.h"

#include <QString>

#include <memory>
#include <utility>

class ReplaceCommand : public EditCommand {
public:
    static std::unique_ptr<ReplaceCommand> insert(
        int offset,
        const QString& text,
        const SelectionRange& beforeSelection,
        const SelectionRange& afterSelection);
    static std::unique_ptr<ReplaceCommand> erase(
        int offset,
        int removedLength,
        const SelectionRange& beforeSelection,
        const SelectionRange& afterSelection);
    static std::unique_ptr<ReplaceCommand> replace(
        int offset,
        int removedLength,
        const QString& text,
        const SelectionRange& beforeSelection,
        const SelectionRange& afterSelection);
    static std::unique_ptr<ReplaceCommand> replaceSlice(
        int offset,
        int removedLength,
        TextSlice text,
        const SelectionRange& beforeSelection,
        const SelectionRange& afterSelection);

    EditResult redo(DocumentModel& document) override;
    EditResult undo(DocumentModel& document) override;
    EditFootprint footprint(EditDirection direction,
                            const DocumentModel& document) const override;
    std::size_t estimatedMemoryBytes() const override;
    bool canMergeWith(const EditCommand& other) const override;
    void mergeWith(const EditCommand& other) override;

private:
    ReplaceCommand(int offset,
                   int removedLength,
                   const QString& insertedText,
                   const SelectionRange& beforeSelection,
                   const SelectionRange& afterSelection,
                   bool mergeableInsert,
                   int mergeableDeleteDirection)
        : m_offset(offset)
        , m_removedLength(removedLength)
        , m_insertedText(insertedText)
        , m_beforeSelection(beforeSelection)
        , m_afterSelection(afterSelection)
        , m_mergeableInsert(mergeableInsert)
        , m_mergeableDeleteDirection(mergeableDeleteDirection)
    {
    }

    ReplaceCommand(int offset,
                   int removedLength,
                   TextSlice insertedSlice,
                   const SelectionRange& beforeSelection,
                   const SelectionRange& afterSelection)
        : m_offset(offset)
        , m_removedLength(removedLength)
        , m_insertedSlice(std::move(insertedSlice))
        , m_beforeSelection(beforeSelection)
        , m_afterSelection(afterSelection)
        , m_usesInsertedSlice(true)
    {
    }

    static int eraseMergeDirection(int offset,
                                   int removedLength,
                                   const SelectionRange& beforeSelection,
                                   const SelectionRange& afterSelection);
    bool isMergeableInsert() const;
    bool isMergeableDelete() const;
    void prependRemovedSlice(const TextSlice& slice);
    void appendRemovedSlice(const TextSlice& slice);
    int insertedLength() const;

private:
    int m_offset = 0;
    int m_removedLength = 0;
    TextSlice m_removedSlice;
    QString m_insertedText;
    TextSlice m_insertedSlice;
    SelectionRange m_beforeSelection;
    SelectionRange m_afterSelection;
    bool m_mergeableInsert = false;
    int m_mergeableDeleteDirection = 0;
    bool m_usesInsertedSlice = false;
    int m_beforeContentStateId = -1;
    int m_afterContentStateId = -1;
};

#include "document/DocumentModel.h"

inline std::unique_ptr<ReplaceCommand> ReplaceCommand::insert(
    int offset,
    const QString& text,
    const SelectionRange& beforeSelection,
    const SelectionRange& afterSelection)
{
    const bool mergeable = text.length() == 1
        && text.at(0) != QLatin1Char('\n')
        && text.at(0) != QLatin1Char('\t');
    return std::unique_ptr<ReplaceCommand>(new ReplaceCommand(
        offset, 0, text, beforeSelection, afterSelection, mergeable, 0));
}

inline std::unique_ptr<ReplaceCommand> ReplaceCommand::erase(
    int offset,
    int removedLength,
    const SelectionRange& beforeSelection,
    const SelectionRange& afterSelection)
{
    return std::unique_ptr<ReplaceCommand>(new ReplaceCommand(
        offset,
        removedLength,
        QString(),
        beforeSelection,
        afterSelection,
        false,
        eraseMergeDirection(offset, removedLength, beforeSelection, afterSelection)));
}

inline std::unique_ptr<ReplaceCommand> ReplaceCommand::replace(
    int offset,
    int removedLength,
    const QString& text,
    const SelectionRange& beforeSelection,
    const SelectionRange& afterSelection)
{
    return std::unique_ptr<ReplaceCommand>(new ReplaceCommand(
        offset, removedLength, text, beforeSelection, afterSelection, false, 0));
}

inline std::unique_ptr<ReplaceCommand> ReplaceCommand::replaceSlice(
    int offset,
    int removedLength,
    TextSlice text,
    const SelectionRange& beforeSelection,
    const SelectionRange& afterSelection)
{
    return std::unique_ptr<ReplaceCommand>(new ReplaceCommand(
        offset, removedLength, std::move(text), beforeSelection, afterSelection));
}

inline int ReplaceCommand::eraseMergeDirection(
    int offset,
    int removedLength,
    const SelectionRange& beforeSelection,
    const SelectionRange& afterSelection)
{
    if (removedLength != 1 || !beforeSelection.isEmpty() || !afterSelection.isEmpty()) {
        return 0;
    }
    if (beforeSelection.cursorOffset() == offset + 1
        && afterSelection.cursorOffset() == offset) {
        return -1;
    }
    return beforeSelection.cursorOffset() == offset
            && afterSelection.cursorOffset() == offset
        ? 1
        : 0;
}

inline EditResult ReplaceCommand::redo(DocumentModel& document)
{
    if (m_afterContentStateId >= 0) {
        document.prepareContentState(m_afterContentStateId);
    } else {
        m_beforeContentStateId = document.contentStateId();
    }
    m_removedSlice = document.slice(m_offset, m_removedLength);
    const DocumentMutationResult mutation = m_usesInsertedSlice
        ? document.replaceWithSlice(m_offset, m_removedLength, m_insertedSlice)
        : document.replace(m_offset, m_removedLength, m_insertedText);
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

inline EditResult ReplaceCommand::undo(DocumentModel& document)
{
    document.prepareContentState(m_beforeContentStateId);
    EditResult result;
    const DocumentMutationResult mutation = document.replaceWithSlice(
        m_offset, insertedLength(), m_removedSlice);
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

inline std::size_t ReplaceCommand::estimatedMemoryBytes() const
{
    return sizeof(ReplaceCommand)
        + m_removedSlice.estimatedMemoryBytes()
        + (m_usesInsertedSlice
               ? m_insertedSlice.estimatedMemoryBytes()
               : static_cast<std::size_t>(m_insertedText.length()) * sizeof(QChar));
}

inline EditFootprint ReplaceCommand::footprint(
    EditDirection direction,
    const DocumentModel& document) const
{
    EditFootprint value;
    const qint64 insertedLineBreaks = m_usesInsertedSlice
        ? m_insertedSlice.lineBreakCount()
        : m_insertedText.count(QLatin1Char('\n'));
    const qint64 removedLineBreaks = direction == EditDirection::Redo
        ? document.lineBreakCount(m_offset, m_removedLength)
        : m_removedSlice.lineBreakCount();
    if (direction == EditDirection::Redo) {
        value.removedLength = m_removedLength;
        value.insertedLength = insertedLength();
        value.removedLineBreaks = removedLineBreaks;
        value.insertedLineBreaks = insertedLineBreaks;
    } else {
        value.removedLength = insertedLength();
        value.insertedLength = m_removedLength;
        value.removedLineBreaks = insertedLineBreaks;
        value.insertedLineBreaks = removedLineBreaks;
    }
    return value;
}

inline bool ReplaceCommand::canMergeWith(const EditCommand& other) const
{
    const ReplaceCommand* next = dynamic_cast<const ReplaceCommand*>(&other);
    if (!next) {
        return false;
    }
    if (m_usesInsertedSlice || next->m_usesInsertedSlice) {
        return false;
    }
    const qint64 mergedCharacters = static_cast<qint64>(m_removedLength)
        + insertedLength()
        + next->m_removedLength
        + next->insertedLength();
    if (mergedCharacters > EditorLimits::MaximumInteractiveOperationBytes
            / static_cast<qint64>(sizeof(QChar))) {
        return false;
    }
    if (isMergeableInsert() && next->isMergeableInsert()) {
        return m_offset + m_insertedText.length() == next->m_offset
            && m_afterSelection.cursorOffset() == next->m_beforeSelection.cursorOffset();
    }
    if (!isMergeableDelete() || !next->isMergeableDelete()
        || m_mergeableDeleteDirection != next->m_mergeableDeleteDirection
        || m_afterSelection.cursorOffset() != next->m_beforeSelection.cursorOffset()) {
        return false;
    }
    return m_mergeableDeleteDirection < 0
        ? next->m_offset + next->m_removedLength == m_offset
        : next->m_offset == m_offset;
}

inline void ReplaceCommand::mergeWith(const EditCommand& other)
{
    const ReplaceCommand* next = dynamic_cast<const ReplaceCommand*>(&other);
    if (!next || !canMergeWith(other)) {
        return;
    }
    if (isMergeableInsert()) {
        m_insertedText += next->m_insertedText;
    } else if (m_mergeableDeleteDirection < 0) {
        prependRemovedSlice(next->m_removedSlice);
        m_offset = next->m_offset;
        m_removedLength += next->m_removedLength;
    } else {
        appendRemovedSlice(next->m_removedSlice);
        m_removedLength += next->m_removedLength;
    }
    m_afterSelection = next->m_afterSelection;
    m_afterContentStateId = next->m_afterContentStateId;
}

inline bool ReplaceCommand::isMergeableInsert() const
{
    if (m_usesInsertedSlice || m_removedLength != 0 || !m_removedSlice.isEmpty()) {
        return false;
    }
    if (!m_beforeSelection.isEmpty() || !m_afterSelection.isEmpty()) {
        return false;
    }
    if (!m_mergeableInsert || m_insertedText.isEmpty()) {
        return false;
    }
    // The flag is set only for a single ordinary input character. A merged
    // command can only contain other commands that passed this same check, so
    // rescanning the entire accumulated text here would make typing O(n^2).
    return true;
}

inline bool ReplaceCommand::isMergeableDelete() const
{
    return !m_usesInsertedSlice
        && m_mergeableDeleteDirection != 0
        && m_removedLength > 0
        && m_insertedText.isEmpty()
        && m_beforeSelection.isEmpty()
        && m_afterSelection.isEmpty();
}

inline int ReplaceCommand::insertedLength() const
{
    return m_usesInsertedSlice ? m_insertedSlice.length() : m_insertedText.length();
}

inline void ReplaceCommand::prependRemovedSlice(const TextSlice& slice)
{
    if (slice.isEmpty()) {
        return;
    }
    if (m_removedSlice.lineStartsKnown && slice.lineStartsKnown) {
        QVector<int> combined;
        combined.reserve(slice.relativeLineStarts.size() + m_removedSlice.relativeLineStarts.size());
        combined += slice.relativeLineStarts;
        for (int relativeOffset : m_removedSlice.relativeLineStarts) {
            combined.append(slice.length() + relativeOffset);
        }
        m_removedSlice.relativeLineStarts.swap(combined);
    } else {
        m_removedSlice.relativeLineStarts.clear();
        m_removedSlice.lineStartsKnown = false;
    }
    if (!m_removedSlice.spans.isEmpty() && !slice.spans.isEmpty()) {
        const TextSliceSpan& prefix = slice.spans.last();
        TextSliceSpan& first = m_removedSlice.spans.first();
        if (prefix.buffer.constData() == first.buffer.constData()
            && prefix.start + prefix.length == first.start) {
            first.start = prefix.start;
            first.length += prefix.length;
            for (int i = slice.spans.size() - 2; i >= 0; --i) {
                m_removedSlice.spans.prepend(slice.spans.at(i));
            }
            m_removedSlice.totalLength += slice.totalLength;
            return;
        }
    }
    for (int i = slice.spans.size() - 1; i >= 0; --i) {
        m_removedSlice.spans.prepend(slice.spans.at(i));
    }
    m_removedSlice.totalLength += slice.totalLength;
}

inline void ReplaceCommand::appendRemovedSlice(const TextSlice& slice)
{
    if (slice.isEmpty()) {
        return;
    }
    if (m_removedSlice.lineStartsKnown && slice.lineStartsKnown) {
        m_removedSlice.relativeLineStarts.reserve(m_removedSlice.relativeLineStarts.size()
                                                   + slice.relativeLineStarts.size());
        for (int relativeOffset : slice.relativeLineStarts) {
            m_removedSlice.relativeLineStarts.append(m_removedSlice.length() + relativeOffset);
        }
    } else {
        m_removedSlice.relativeLineStarts.clear();
        m_removedSlice.lineStartsKnown = false;
    }
    int firstToAppend = 0;
    if (!m_removedSlice.spans.isEmpty() && !slice.spans.isEmpty()) {
        TextSliceSpan& last = m_removedSlice.spans.last();
        const TextSliceSpan& suffix = slice.spans.first();
        if (last.buffer.constData() == suffix.buffer.constData()
            && last.start + last.length == suffix.start) {
            last.length += suffix.length;
            firstToAppend = 1;
        }
    }
    for (int i = firstToAppend; i < slice.spans.size(); ++i) {
        m_removedSlice.spans.append(slice.spans.at(i));
    }
    m_removedSlice.totalLength += slice.totalLength;
}
