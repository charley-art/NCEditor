#pragma once

#include "document/TextSlice.h"

#include <QString>
#include <QVector>

#include <cstddef>

class LineIndex {
public:
    void reset();
    void setLineStarts(const QVector<int>& lineStarts);
    void adoptLineStarts(QVector<int>&& lineStarts);
    void appendLineStart(int offset);
    int lineCount() const;
    int lineStart(int line) const;
    int nextLineStart(int line, int documentLength) const;
    int lineFromOffset(int offset) const;
    int columnFromOffset(int offset) const;
    int lineBreakCountForRange(int offset, int length) const;
    QVector<int> relativeLineStartsForRange(int offset, int length) const;
    void replace(int offset, int removedLength, const QString& insertedText);
    void replace(int offset, int removedLength, const TextSlice& insertedText);
    std::size_t estimatedMemoryBytes() const;

private:
    struct Block {
        QVector<int> starts;
        int delta = 0;
    };

    int firstLineStartGreaterThan(int offset) const;
    int blockForLine(int line) const;
    int splitAtLine(int line);
    void addSuffixDelta(int firstLine, int delta);
    void replaceLines(int removeBegin, int removeEnd,
                      const QVector<int>& insertedLineStarts, int delta);
    void rebuildBlockFirstLines();
    void mergeSmallNeighbors(int aroundBlock);
    void materializeBlock(int blockIndex);
    void materializePendingBlockDeltas();
    int pendingDeltaForBlock(int blockIndex) const;
    void addPendingDeltaRange(int firstBlock, int lastBlock, int delta);
    void initializeFromStarts(QVector<int>&& lineStarts);

private:
    QVector<Block> m_blocks;
    QVector<int> m_blockFirstLines;
    QVector<int> m_pendingBlockDeltaTree;
    int m_lineCount = 0;
};
