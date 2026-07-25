#include "document/LineIndex.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace {

constexpr int TargetBlockSize = 1024;
constexpr int MaximumMergedBlockSize = TargetBlockSize * 2;

}

void LineIndex::reset()
{
    m_blocks.clear();
    m_blockFirstLines.clear();
    Block block;
    block.starts.append(0);
    m_blocks.append(std::move(block));
    m_blockFirstLines.append(0);
    m_pendingBlockDeltaTree.fill(0, 2);
    m_lineCount = 1;
}

void LineIndex::setLineStarts(const QVector<int>& lineStarts)
{
    QVector<int> normalized;
    normalized.reserve(std::max(1, lineStarts.size()));
    normalized.append(0);
    for (int value : lineStarts) {
        value = std::max(0, value);
        if (value > normalized.last()) {
            normalized.append(value);
        }
    }
    initializeFromStarts(std::move(normalized));
}

void LineIndex::adoptLineStarts(QVector<int>&& lineStarts)
{
    if (lineStarts.isEmpty() || lineStarts.first() != 0
        || !std::is_sorted(lineStarts.cbegin(), lineStarts.cend())) {
        setLineStarts(lineStarts);
        return;
    }
    initializeFromStarts(std::move(lineStarts));
}

void LineIndex::initializeFromStarts(QVector<int>&& lineStarts)
{
    if (lineStarts.isEmpty()) {
        lineStarts.append(0);
    }
    m_blocks.clear();
    m_blockFirstLines.clear();
    m_lineCount = lineStarts.size();
    m_blocks.reserve((m_lineCount + TargetBlockSize - 1) / TargetBlockSize);
    for (int begin = 0; begin < lineStarts.size(); begin += TargetBlockSize) {
        Block block;
        const int count = std::min(TargetBlockSize, lineStarts.size() - begin);
        block.starts.reserve(count);
        for (int i = 0; i < count; ++i) {
            block.starts.append(lineStarts.at(begin + i));
        }
        m_blocks.append(std::move(block));
    }
    rebuildBlockFirstLines();
}

void LineIndex::appendLineStart(int offset)
{
    if (m_blocks.isEmpty()) {
        reset();
    }
    Block& last = m_blocks.last();
    if (last.starts.size() >= MaximumMergedBlockSize) {
        materializePendingBlockDeltas();
        Block block;
        block.starts.append(offset);
        m_blocks.append(std::move(block));
        m_blockFirstLines.append(m_lineCount);
        m_pendingBlockDeltaTree.fill(0, m_blocks.size() + 1);
    } else {
        const int lastBlockIndex = m_blocks.size() - 1;
        last.starts.append(offset - last.delta - pendingDeltaForBlock(lastBlockIndex));
    }
    ++m_lineCount;
}

int LineIndex::lineCount() const
{
    return std::max(1, m_lineCount);
}

int LineIndex::blockForLine(int line) const
{
    const auto it = std::upper_bound(m_blockFirstLines.cbegin(), m_blockFirstLines.cend(), line);
    return std::max(0, static_cast<int>(std::distance(m_blockFirstLines.cbegin(), it)) - 1);
}

int LineIndex::lineStart(int line) const
{
    if (m_blocks.isEmpty()) {
        return 0;
    }
    line = std::max(0, std::min(line, m_lineCount - 1));
    const int blockIndex = blockForLine(line);
    const Block& block = m_blocks.at(blockIndex);
    return block.starts.at(line - m_blockFirstLines.at(blockIndex))
        + block.delta + pendingDeltaForBlock(blockIndex);
}

int LineIndex::nextLineStart(int line, int documentLength) const
{
    return line + 1 < m_lineCount ? lineStart(line + 1) : documentLength;
}

int LineIndex::firstLineStartGreaterThan(int offset) const
{
    if (m_blocks.isEmpty()) {
        return 0;
    }

    int low = 0;
    int high = m_blocks.size();
    while (low < high) {
        const int mid = low + (high - low) / 2;
        const Block& block = m_blocks.at(mid);
        if (block.starts.last() + block.delta + pendingDeltaForBlock(mid) <= offset) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }
    if (low >= m_blocks.size()) {
        return m_lineCount;
    }

    const Block& block = m_blocks.at(low);
    const int effectiveDelta = block.delta + pendingDeltaForBlock(low);
    const auto it = std::upper_bound(block.starts.cbegin(), block.starts.cend(),
                                     offset - effectiveDelta);
    return m_blockFirstLines.at(low)
        + static_cast<int>(std::distance(block.starts.cbegin(), it));
}

int LineIndex::lineFromOffset(int offset) const
{
    return std::max(0, firstLineStartGreaterThan(offset) - 1);
}

int LineIndex::columnFromOffset(int offset) const
{
    return offset - lineStart(lineFromOffset(offset));
}

int LineIndex::lineBreakCountForRange(int offset, int length) const
{
    if (m_blocks.isEmpty() || length <= 0) {
        return 0;
    }
    offset = std::max(0, offset);
    const int end = length > std::numeric_limits<int>::max() - offset
        ? std::numeric_limits<int>::max()
        : offset + length;
    return std::max(0,
        firstLineStartGreaterThan(end) - firstLineStartGreaterThan(offset));
}

QVector<int> LineIndex::relativeLineStartsForRange(int offset, int length) const
{
    QVector<int> result;
    if (m_blocks.isEmpty() || length <= 0) {
        return result;
    }

    offset = std::max(0, offset);
    const int end = length > std::numeric_limits<int>::max() - offset
        ? std::numeric_limits<int>::max()
        : offset + length;
    const int firstLine = firstLineStartGreaterThan(offset);
    if (firstLine >= m_lineCount) {
        return result;
    }
    const int endLine = firstLineStartGreaterThan(end);
    result.reserve(std::max(0, endLine - firstLine));

    int blockIndex = blockForLine(firstLine);
    int inner = firstLine - m_blockFirstLines.at(blockIndex);
    for (; blockIndex < m_blocks.size(); ++blockIndex, inner = 0) {
        const Block& block = m_blocks.at(blockIndex);
        const int effectiveDelta = block.delta + pendingDeltaForBlock(blockIndex);
        for (int i = inner; i < block.starts.size(); ++i) {
            const int lineOffset = block.starts.at(i) + effectiveDelta;
            if (lineOffset > end) {
                return result;
            }
            result.append(lineOffset - offset);
        }
    }
    return result;
}

void LineIndex::replace(int offset, int removedLength, const QString& insertedText)
{
    if (m_lineCount == 1 && !insertedText.contains(QLatin1Char('\n'))) {
        return;
    }
    QVector<int> insertedLineStarts;
    for (int i = 0; i < insertedText.length(); ++i) {
        if (insertedText.at(i) == QLatin1Char('\n')) {
            insertedLineStarts.append(offset + i + 1);
        }
    }
    const int removed = std::max(0, removedLength);
    const int removeBegin = firstLineStartGreaterThan(offset);
    const int removeEnd = firstLineStartGreaterThan(offset + removed);
    replaceLines(removeBegin, removeEnd, insertedLineStarts, insertedText.length() - removed);
}

void LineIndex::replace(int offset, int removedLength, const TextSlice& insertedText)
{
    if (insertedText.lineStartsKnown && m_lineCount == 1
        && insertedText.relativeLineStarts.isEmpty()) {
        return;
    }
    if (!insertedText.lineStartsKnown && m_lineCount == 1) {
        bool containsNewline = false;
        for (const TextSliceSpan& span : insertedText.spans) {
            const int newline = span.buffer.indexOf(QLatin1Char('\n'), span.start);
            if (newline >= span.start && newline < span.start + span.length) {
                containsNewline = true;
                break;
            }
        }
        if (!containsNewline) {
            return;
        }
    }
    QVector<int> insertedLineStarts;
    if (insertedText.lineStartsKnown) {
        insertedLineStarts.reserve(insertedText.relativeLineStarts.size());
        for (int relativeOffset : insertedText.relativeLineStarts) {
            if (relativeOffset > 0 && relativeOffset <= insertedText.length()) {
                insertedLineStarts.append(offset + relativeOffset);
            }
        }
    } else {
        int insertedOffset = 0;
        for (const TextSliceSpan& span : insertedText.spans) {
            for (int i = 0; i < span.length; ++i) {
                if (span.buffer.at(span.start + i) == QLatin1Char('\n')) {
                    insertedLineStarts.append(offset + insertedOffset + i + 1);
                }
            }
            insertedOffset += span.length;
        }
    }
    const int removed = std::max(0, removedLength);
    const int removeBegin = firstLineStartGreaterThan(offset);
    const int removeEnd = firstLineStartGreaterThan(offset + removed);
    replaceLines(removeBegin, removeEnd, insertedLineStarts, insertedText.length() - removed);
}

int LineIndex::splitAtLine(int line)
{
    if (line <= 0) {
        return 0;
    }
    if (line >= m_lineCount) {
        return m_blocks.size();
    }
    const int blockIndex = blockForLine(line);
    const int inner = line - m_blockFirstLines.at(blockIndex);
    if (inner == 0) {
        return blockIndex;
    }

    materializePendingBlockDeltas();

    Block right;
    right.delta = m_blocks.at(blockIndex).delta;
    const QVector<int>& starts = m_blocks.at(blockIndex).starts;
    right.starts.reserve(starts.size() - inner);
    for (int i = inner; i < starts.size(); ++i) {
        right.starts.append(starts.at(i));
    }
    m_blocks[blockIndex].starts.resize(inner);
    m_blocks.insert(blockIndex + 1, std::move(right));
    rebuildBlockFirstLines();
    return blockIndex + 1;
}

void LineIndex::addSuffixDelta(int firstLine, int delta)
{
    if (delta == 0 || firstLine >= m_lineCount) {
        return;
    }
    const int blockIndex = blockForLine(firstLine);
    const int inner = firstLine - m_blockFirstLines.at(blockIndex);
    materializeBlock(blockIndex);
    Block& block = m_blocks[blockIndex];
    for (int i = inner; i < block.starts.size(); ++i) {
        block.starts[i] += delta;
    }
    addPendingDeltaRange(blockIndex + 1, m_blocks.size() - 1, delta);
}

void LineIndex::replaceLines(int removeBegin, int removeEnd,
                             const QVector<int>& insertedLineStarts, int delta)
{
    if (insertedLineStarts.isEmpty() && removeBegin == removeEnd) {
        addSuffixDelta(removeBegin, delta);
        return;
    }


    materializePendingBlockDeltas();

    splitAtLine(removeEnd);
    const int beginBlock = splitAtLine(removeBegin);
    // Splitting the begin boundary can insert a block before the previously
    // computed end boundary, so derive both boundaries again by line number.
    const int adjustedEndBlock = removeEnd >= m_lineCount
        ? m_blocks.size() : splitAtLine(removeEnd);
    if (adjustedEndBlock > beginBlock) {
        m_blocks.erase(m_blocks.begin() + beginBlock, m_blocks.begin() + adjustedEndBlock);
    }
    m_lineCount -= removeEnd - removeBegin;

    int insertionBlock = beginBlock;
    if (!insertedLineStarts.isEmpty()) {
        Block inserted;
        inserted.starts = insertedLineStarts;
        m_blocks.insert(insertionBlock, std::move(inserted));
        m_lineCount += insertedLineStarts.size();
    }

    if (m_blocks.isEmpty()) {
        reset();
        return;
    }
    rebuildBlockFirstLines();
    mergeSmallNeighbors(std::max(0, beginBlock - 1));
    addSuffixDelta(removeBegin + insertedLineStarts.size(), delta);
}

void LineIndex::materializeBlock(int blockIndex)
{
    Block& block = m_blocks[blockIndex];
    const int pendingDelta = pendingDeltaForBlock(blockIndex);
    const int effectiveDelta = block.delta + pendingDelta;
    if (effectiveDelta == 0 && pendingDelta == 0) {
        return;
    }
    for (int& value : block.starts) {
        value += effectiveDelta;
    }
    block.delta = 0;
    if (pendingDelta != 0) {
        addPendingDeltaRange(blockIndex, blockIndex, -pendingDelta);
    }
}

void LineIndex::materializePendingBlockDeltas()
{
    if (m_pendingBlockDeltaTree.isEmpty()) {
        return;
    }
    for (int blockIndex = 0; blockIndex < m_blocks.size(); ++blockIndex) {
        m_blocks[blockIndex].delta += pendingDeltaForBlock(blockIndex);
    }
    m_pendingBlockDeltaTree.fill(0, m_blocks.size() + 1);
}

int LineIndex::pendingDeltaForBlock(int blockIndex) const
{
    if (blockIndex < 0 || blockIndex >= m_blocks.size()
        || blockIndex + 1 >= m_pendingBlockDeltaTree.size()) {
        return 0;
    }
    int delta = 0;
    for (int i = blockIndex + 1; i > 0; i -= i & -i) {
        delta += m_pendingBlockDeltaTree.at(i);
    }
    return delta;
}

void LineIndex::addPendingDeltaRange(int firstBlock, int lastBlock, int delta)
{
    if (delta == 0 || m_blocks.isEmpty()) {
        return;
    }
    firstBlock = std::max(0, firstBlock);
    lastBlock = std::min(lastBlock, m_blocks.size() - 1);
    if (firstBlock > lastBlock) {
        return;
    }
    if (m_pendingBlockDeltaTree.size() != m_blocks.size() + 1) {
        materializePendingBlockDeltas();
        m_pendingBlockDeltaTree.fill(0, m_blocks.size() + 1);
    }
    auto addPoint = [this](int blockIndex, int value) {
        for (int i = blockIndex + 1; i < m_pendingBlockDeltaTree.size(); i += i & -i) {
            m_pendingBlockDeltaTree[i] += value;
        }
    };
    addPoint(firstBlock, delta);
    if (lastBlock + 1 < m_blocks.size()) {
        addPoint(lastBlock + 1, -delta);
    }
}

void LineIndex::mergeSmallNeighbors(int aroundBlock)
{
    materializePendingBlockDeltas();
    if (m_blocks.size() < 2) {
        rebuildBlockFirstLines();
        return;
    }
    int i = std::max(0, std::min(aroundBlock, m_blocks.size() - 2));
    const int last = std::min(m_blocks.size() - 2, i + 2);
    while (i <= last && i + 1 < m_blocks.size()) {
        if (m_blocks.at(i).starts.size() + m_blocks.at(i + 1).starts.size()
            <= MaximumMergedBlockSize) {
            materializeBlock(i);
            materializeBlock(i + 1);
            m_blocks[i].starts += m_blocks.at(i + 1).starts;
            m_blocks.removeAt(i + 1);
        } else {
            ++i;
        }
    }
    rebuildBlockFirstLines();
}

std::size_t LineIndex::estimatedMemoryBytes() const
{
    std::size_t bytes = sizeof(LineIndex)
        + static_cast<std::size_t>(m_blocks.capacity()) * sizeof(Block)
        + static_cast<std::size_t>(m_blockFirstLines.capacity()) * sizeof(int)
        + static_cast<std::size_t>(m_pendingBlockDeltaTree.capacity()) * sizeof(int);
    for (const Block& block : m_blocks) {
        bytes += static_cast<std::size_t>(block.starts.capacity()) * sizeof(int);
    }
    return bytes;
}

void LineIndex::rebuildBlockFirstLines()
{
    m_blockFirstLines.clear();
    m_blockFirstLines.reserve(m_blocks.size());
    int firstLine = 0;
    for (const Block& block : m_blocks) {
        m_blockFirstLines.append(firstLine);
        firstLine += block.starts.size();
    }
    m_lineCount = firstLine;
    m_pendingBlockDeltaTree.fill(0, m_blocks.size() + 1);
}
