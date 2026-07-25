#include "document/PieceTable.h"

#include <algorithm>
#include <unordered_set>
#include <utility>

namespace {

constexpr int MaximumGrowingAddBufferLength = 1024 * 1024;
constexpr int MaximumEagerDetachLength = 4096;

bool canAppendWithoutDetaching(const QString& buffer, const QString& insertedText)
{
    return buffer.isDetached()
        && insertedText.length() <= MaximumGrowingAddBufferLength
            - std::min(buffer.length(), MaximumGrowingAddBufferLength);
}

}

void PieceTable::setText(const QString& text)
{
    m_root.reset();
    m_accountedStorageBytes = 0;
    m_length = text.length();
    m_priorityState = 0x9e3779b9U;
    ++m_storageGeneration;
    m_removedQCharsSinceCompaction = 0;
    m_createdBuffersSinceCompaction = 0;
    m_compactionRecommended = false;
    if (!text.isEmpty()) {
        Piece piece;
        piece.buffer = BufferKind::Original;
        piece.storage = makeStorage(text);
        piece.length = text.length();
        m_root = makeNode(piece);
    }
}

void PieceTable::setTextChunks(const QVector<QString>& chunks)
{
    m_root.reset();
    m_accountedStorageBytes = 0;
    m_length = 0;
    m_priorityState = 0x9e3779b9U;
    ++m_storageGeneration;
    m_removedQCharsSinceCompaction = 0;
    m_createdBuffersSinceCompaction = 0;
    m_compactionRecommended = false;

    QVector<Piece> pieces;
    pieces.reserve(chunks.size());
    for (const QString& chunk : chunks) {
        if (chunk.isEmpty()) {
            continue;
        }
        Piece piece;
        piece.buffer = BufferKind::Original;
        piece.storage = makeStorage(chunk);
        piece.length = chunk.length();
        pieces.append(piece);
        m_length += piece.length;
    }
    rebuildFromPieces(pieces);
    recomputeCompactionRecommendation();
}

void PieceTable::setTextChunks(QVector<QString>&& chunks)
{
    m_root.reset();
    m_accountedStorageBytes = 0;
    m_length = 0;
    m_priorityState = 0x9e3779b9U;
    ++m_storageGeneration;
    m_removedQCharsSinceCompaction = 0;
    m_createdBuffersSinceCompaction = 0;
    m_compactionRecommended = false;

    QVector<Piece> pieces;
    pieces.reserve(chunks.size());
    for (QString& chunk : chunks) {
        if (chunk.isEmpty()) {
            continue;
        }
        Piece piece;
        piece.buffer = BufferKind::Original;
        piece.storage = makeStorage(std::move(chunk));
        piece.length = piece.storage->length();
        pieces.append(piece);
        m_length += piece.length;
    }
    rebuildFromPieces(pieces);
    recomputeCompactionRecommendation();
}

int PieceTable::length() const
{
    return m_length;
}

QString PieceTable::allText() const
{
    QString result;
    result.reserve(m_length);
    forEachPiece([&result](const QString& buffer, int start, int length) {
        result.append(buffer.constData() + start, length);
    });
    return result;
}

QString PieceTable::text(int offset, int length) const
{
    offset = clampOffset(offset);
    length = std::max(0, std::min(length, m_length - offset));
    if (length == 0) {
        return {};
    }

    QString result;
    result.reserve(length);
    visitRange(m_root.get(), 0, offset, offset + length,
               [this, &result](const Piece& piece, int localStart, int takeLength) {
        const QString& buffer = bufferFor(piece);
        result.append(buffer.constData() + piece.start + localStart, takeLength);
    });
    return result;
}

TextSlice PieceTable::slice(int offset, int length) const
{
    TextSlice result;
    offset = clampOffset(offset);
    length = std::max(0, std::min(length, m_length - offset));
    if (length == 0) {
        return result;
    }

    result.spans.reserve(4);
    visitRange(m_root.get(), 0, offset, offset + length,
               [this, &result](const Piece& piece, int localStart, int takeLength) {
        TextSliceSpan span;
        span.buffer = bufferFor(piece);
        span.start = piece.start + localStart;
        span.length = takeLength;
        result.spans.append(span);
        result.totalLength += takeLength;
    });
    return result;
}

QChar PieceTable::charAt(int offset) const
{
    if (offset < 0 || offset >= m_length) {
        return {};
    }

    const Node* node = m_root.get();
    int relativeOffset = offset;
    while (node) {
        const int leftLength = node->left ? node->left->subtreeLength : 0;
        if (relativeOffset < leftLength) {
            node = node->left.get();
            continue;
        }
        if (relativeOffset < leftLength + node->piece.length) {
            return bufferFor(node->piece).at(node->piece.start + relativeOffset - leftLength);
        }
        relativeOffset -= leftLength + node->piece.length;
        node = node->right.get();
    }
    return {};
}

void PieceTable::replace(int offset, int length, const QString& insertedText)
{
    offset = clampOffset(offset);
    length = std::max(0, std::min(length, m_length - offset));

    NodePtr left;
    NodePtr tail;
    NodePtr removed;
    NodePtr right;
    splitTree(std::move(m_root), offset, left, tail);
    splitTree(std::move(tail), length, removed, right);

    NodePtr inserted;
    int createdBufferCount = 0;
    if (!insertedText.isEmpty()) {
        const bool appended = length == 0 && tryAppendToRightmost(left.get(), insertedText);
        if (!appended) {
            Piece piece;
            piece.buffer = BufferKind::Add;
            piece.storage = makeStorage(insertedText);
            piece.length = insertedText.length();
            if (insertedText.length() <= MaximumEagerDetachLength) {
                piece.storage->detach();
            }
            inserted = makeNode(piece);
            createdBufferCount = 1;
        }
    }

    m_root = joinTrees(joinTrees(std::move(left), std::move(inserted)), std::move(right));
    m_length = m_length - length + insertedText.length();
    noteLogicalMutation(length, createdBufferCount);
}

void PieceTable::replaceWithSlice(int offset, int length, const TextSlice& insertedText)
{
    offset = clampOffset(offset);
    length = std::max(0, std::min(length, m_length - offset));
    const qint64 additionalBytes = additionalStorageBytes(insertedText);

    NodePtr left;
    NodePtr tail;
    NodePtr removed;
    NodePtr right;
    splitTree(std::move(m_root), offset, left, tail);
    splitTree(std::move(tail), length, removed, right);

    NodePtr inserted;
    int createdBufferCount = 0;
    for (const TextSliceSpan& span : insertedText.spans) {
        if (span.length <= 0) {
            continue;
        }
        Piece piece;
        piece.buffer = BufferKind::Shared;
        piece.storage = makeStorage(span.buffer, false);
        piece.start = span.start;
        piece.length = span.length;
        inserted = mergeTrees(std::move(inserted), makeNode(piece));
        ++createdBufferCount;
    }

    m_root = joinTrees(joinTrees(std::move(left), std::move(inserted)), std::move(right));
    m_length = m_length - length + insertedText.length();
    m_accountedStorageBytes += static_cast<std::size_t>(
        std::max<qint64>(0, additionalBytes));
    noteLogicalMutation(length, createdBufferCount);
}

bool PieceTable::compactionRecommended() const noexcept
{
    return m_compactionRecommended;
}

quint64 PieceTable::storageGeneration() const noexcept
{
    return m_storageGeneration;
}

PreparedStorageCompactionCandidate PieceTable::selectCompactionCandidate(
    int maximumLength) const
{
    PreparedStorageCompactionCandidate candidate;
    maximumLength = std::max(0, maximumLength);
    if (maximumLength <= 0) {
        return candidate;
    }

    const QVector<Piece> pieces = flattenedPieces();
    QVector<int> offsets;
    offsets.reserve(pieces.size());
    int logicalOffset = 0;
    for (const Piece& piece : pieces) {
        offsets.append(logicalOffset);
        logicalOffset += piece.length;
    }

    int left = 0;
    qint64 windowLength = 0;
    qint64 windowBenefit = 0;
    qint64 bestBenefit = 0;
    int bestLeft = -1;
    int bestRight = -1;
    auto pieceBenefit = [](const Piece& piece) -> qint64 {
        const qint64 storageLength = piece.storage
            ? piece.storage->capacity()
            : piece.length;
        const qint64 wasted = std::max<qint64>(0, storageLength - piece.length);
        return 256 + wasted * static_cast<qint64>(sizeof(QChar));
    };

    for (int right = 0; right < pieces.size(); ++right) {
        windowLength += pieces.at(right).length;
        windowBenefit += pieceBenefit(pieces.at(right));
        while (left <= right && windowLength > maximumLength) {
            windowLength -= pieces.at(left).length;
            windowBenefit -= pieceBenefit(pieces.at(left));
            ++left;
        }
        const int count = right - left + 1;
        const bool useful = count > 1
            || windowBenefit >= WastedQCharsCompactionThreshold
                * static_cast<qint64>(sizeof(QChar));
        if (useful && windowBenefit > bestBenefit && windowLength > 0) {
            bestBenefit = windowBenefit;
            bestLeft = left;
            bestRight = right;
        }
    }

    if (bestLeft < 0 || bestRight < bestLeft) {
        return candidate;
    }
    candidate.offset = offsets.at(bestLeft);
    candidate.length = offsets.at(bestRight) + pieces.at(bestRight).length
        - candidate.offset;
    candidate.source = slice(candidate.offset, candidate.length);
    candidate.expectedStorageGeneration = m_storageGeneration;
    return candidate;
}

bool PieceTable::commitCompactionCandidate(
    MaterializedStorageCompactionCandidate candidate)
{
    const int offset = clampOffset(candidate.offset);
    const int length = candidate.length;
    if (candidate.canceled
        || candidate.expectedStorageGeneration != m_storageGeneration
        || offset != candidate.offset
        || length <= 0
        || candidate.text.length() != length
        || length > m_length - offset) {
        return false;
    }

    NodePtr left;
    NodePtr tail;
    NodePtr removed;
    NodePtr right;
    splitTree(std::move(m_root), offset, left, tail);
    splitTree(std::move(tail), length, removed, right);

    NodePtr replacement;
    Piece piece;
    piece.buffer = BufferKind::Original;
    piece.storage = makeStorage(std::move(candidate.text));
    piece.length = length;
    replacement = makeNode(piece);
    m_root = joinTrees(joinTrees(std::move(left), std::move(replacement)), std::move(right));
    ++m_storageGeneration;
    return true;
}

void PieceTable::finishCompaction()
{
    QVector<Piece> pieces = flattenedPieces();
    QVector<Piece> coalesced;
    coalesced.reserve(pieces.size());
    for (const Piece& piece : pieces) {
        if (piece.length <= 0) {
            continue;
        }
        if (!coalesced.isEmpty() && canCoalesce(coalesced.last(), piece)) {
            coalesced.last().length += piece.length;
        } else {
            coalesced.append(piece);
        }
    }
    rebuildFromPieces(coalesced);
    m_accountedStorageBytes = storedBufferBytes();
    m_removedQCharsSinceCompaction = 0;
    m_createdBuffersSinceCompaction = 0;
    m_compactionRecommended = false;
    recomputeCompactionRecommendation(true);
}

std::size_t PieceTable::storedBufferBytes() const
{
    std::size_t bytes = 0;
    std::unordered_set<const QString*> visited;
    visitPieces(m_root.get(), [&bytes, &visited](const Piece& piece) {
        const QString* storage = piece.storage.get();
        if (storage && visited.insert(storage).second) {
            bytes += static_cast<std::size_t>(storage->capacity()) * sizeof(QChar);
        }
    });
    return bytes;
}

std::size_t PieceTable::estimatedMemoryBytes() const
{
    return sizeof(PieceTable)
        + m_accountedStorageBytes
        + static_cast<std::size_t>(pieceCount()) * sizeof(Node);
}

qint64 PieceTable::additionalStorageBytes(const TextSlice& slice) const
{
    std::unordered_set<const QChar*> ownedStorage;
    visitPieces(m_root.get(), [&ownedStorage](const Piece& piece) {
        if (piece.storage && piece.storage->constData()) {
            ownedStorage.insert(piece.storage->constData());
        }
    });

    qint64 bytes = 0;
    std::unordered_set<const QChar*> countedStorage;
    for (const TextSliceSpan& span : slice.spans) {
        const QChar* storage = span.buffer.constData();
        if (storage
            && ownedStorage.find(storage) == ownedStorage.end()
            && countedStorage.insert(storage).second) {
            bytes += static_cast<qint64>(span.buffer.capacity()) * sizeof(QChar);
        }
    }
    return bytes;
}

int PieceTable::storedBufferCount() const
{
    std::unordered_set<const QString*> visited;
    visitPieces(m_root.get(), [&visited](const Piece& piece) {
        if (piece.storage) {
            visited.insert(piece.storage.get());
        }
    });
    return static_cast<int>(visited.size());
}

int PieceTable::pieceCount() const
{
    return nodeCount(m_root);
}

void PieceTable::forEachPiece(const std::function<void(const QString& buffer, int start, int length)>& visitor) const
{
    visitPieces(m_root.get(), [this, &visitor](const Piece& piece) {
        if (piece.length > 0) {
            visitor(bufferFor(piece), piece.start, piece.length);
        }
    });
}

void PieceTable::forEachChunk(const std::function<void(int offset, const QString& text)>& visitor) const
{
    int offset = 0;
    forEachPiece([&offset, &visitor](const QString& buffer, int start, int length) {
        const QString chunk = start == 0 && length == buffer.length()
            ? buffer
            : buffer.mid(start, length);
        visitor(offset, chunk);
        offset += length;
    });
}

void PieceTable::forEachSpan(const std::function<void(int offset, const QString& buffer, int start, int length)>& visitor) const
{
    int offset = 0;
    forEachPiece([&offset, &visitor](const QString& buffer, int start, int length) {
        visitor(offset, buffer, start, length);
        offset += length;
    });
}

int PieceTable::nodeLength(const NodePtr& node)
{
    return node ? node->subtreeLength : 0;
}

int PieceTable::nodeCount(const NodePtr& node)
{
    return node ? node->subtreeCount : 0;
}

void PieceTable::updateNode(Node* node)
{
    if (!node) {
        return;
    }
    node->subtreeLength = node->piece.length
        + (node->left ? node->left->subtreeLength : 0)
        + (node->right ? node->right->subtreeLength : 0);
    node->subtreeCount = 1
        + (node->left ? node->left->subtreeCount : 0)
        + (node->right ? node->right->subtreeCount : 0);
}

PieceTable::NodePtr PieceTable::mergeTrees(NodePtr left, NodePtr right)
{
    if (!left) {
        return right;
    }
    if (!right) {
        return left;
    }
    if (left->priority >= right->priority) {
        left->right = mergeTrees(std::move(left->right), std::move(right));
        updateNode(left.get());
        return left;
    }
    right->left = mergeTrees(std::move(left), std::move(right->left));
    updateNode(right.get());
    return right;
}

const PieceTable::Node* PieceTable::leftmostNode(const Node* node)
{
    while (node && node->left) {
        node = node->left.get();
    }
    return node;
}

const PieceTable::Node* PieceTable::rightmostNode(const Node* node)
{
    while (node && node->right) {
        node = node->right.get();
    }
    return node;
}

PieceTable::Piece PieceTable::takeLeftmost(NodePtr& tree)
{
    if (!tree) {
        return {};
    }
    if (tree->left) {
        Piece piece = takeLeftmost(tree->left);
        updateNode(tree.get());
        return piece;
    }
    Piece piece = tree->piece;
    tree = std::move(tree->right);
    return piece;
}

PieceTable::Piece PieceTable::takeRightmost(NodePtr& tree)
{
    if (!tree) {
        return {};
    }
    if (tree->right) {
        Piece piece = takeRightmost(tree->right);
        updateNode(tree.get());
        return piece;
    }
    Piece piece = tree->piece;
    tree = std::move(tree->left);
    return piece;
}

PieceTable::NodePtr PieceTable::makeNode(const Piece& piece)
{
    NodePtr node(new Node);
    node->piece = piece;
    node->priority = nextPriority();
    node->subtreeLength = piece.length;
    return node;
}

void PieceTable::splitTree(NodePtr tree, int offset, NodePtr& left, NodePtr& right)
{
    if (!tree) {
        left.reset();
        right.reset();
        return;
    }

    offset = std::max(0, std::min(offset, tree->subtreeLength));
    const int leftLength = tree->left ? tree->left->subtreeLength : 0;
    const int pieceEnd = leftLength + tree->piece.length;
    if (offset < leftLength) {
        splitTree(std::move(tree->left), offset, left, tree->left);
        updateNode(tree.get());
        right = std::move(tree);
        return;
    }
    if (offset > pieceEnd) {
        splitTree(std::move(tree->right), offset - pieceEnd, tree->right, right);
        updateNode(tree.get());
        left = std::move(tree);
        return;
    }
    if (offset == leftLength) {
        left = std::move(tree->left);
        tree->left.reset();
        updateNode(tree.get());
        right = std::move(tree);
        return;
    }
    if (offset == pieceEnd) {
        right = std::move(tree->right);
        tree->right.reset();
        updateNode(tree.get());
        left = std::move(tree);
        return;
    }

    const int innerOffset = offset - leftLength;
    Piece leftPiece = tree->piece;
    Piece rightPiece = tree->piece;
    leftPiece.length = innerOffset;
    rightPiece.start += innerOffset;
    rightPiece.length -= innerOffset;
    NodePtr oldLeft = std::move(tree->left);
    NodePtr oldRight = std::move(tree->right);
    left = mergeTrees(std::move(oldLeft), makeNode(leftPiece));
    right = mergeTrees(makeNode(rightPiece), std::move(oldRight));
}

PieceTable::NodePtr PieceTable::joinTrees(NodePtr left, NodePtr right)
{
    if (!left) {
        return right;
    }
    if (!right) {
        return left;
    }

    const Node* leftBoundary = rightmostNode(left.get());
    const Node* rightBoundary = leftmostNode(right.get());
    if (!leftBoundary || !rightBoundary
        || !canCoalesce(leftBoundary->piece, rightBoundary->piece)) {
        return mergeTrees(std::move(left), std::move(right));
    }

    Piece combined = takeRightmost(left);
    const Piece suffix = takeLeftmost(right);
    combined.length += suffix.length;
    NodePtr withCombined = joinTrees(std::move(left), makeNode(combined));
    return joinTrees(std::move(withCombined), std::move(right));
}

bool PieceTable::tryAppendToRightmost(Node* node, const QString& insertedText)
{
    if (!node) {
        return false;
    }
    if (node->right) {
        const bool appended = tryAppendToRightmost(node->right.get(), insertedText);
        if (appended) {
            updateNode(node);
        }
        return appended;
    }
    Piece& piece = node->piece;
    if (piece.buffer != BufferKind::Add || !piece.storage) {
        return false;
    }
    QString& buffer = *piece.storage;
    if (piece.start + piece.length != buffer.length()
        || !canAppendWithoutDetaching(buffer, insertedText)) {
        return false;
    }
    const int previousCapacity = buffer.capacity();
    buffer.append(insertedText);
    m_accountedStorageBytes += static_cast<std::size_t>(
        std::max(0, buffer.capacity() - previousCapacity)) * sizeof(QChar);
    piece.length += insertedText.length();
    updateNode(node);
    return true;
}

void PieceTable::visitRange(const Node* node,
                            int nodeStart,
                            int rangeStart,
                            int rangeEnd,
                            const std::function<void(const Piece&, int, int)>& visitor) const
{
    if (!node || rangeStart >= rangeEnd
        || nodeStart >= rangeEnd || nodeStart + node->subtreeLength <= rangeStart) {
        return;
    }

    const int leftLength = node->left ? node->left->subtreeLength : 0;
    const int pieceStart = nodeStart + leftLength;
    const int pieceEnd = pieceStart + node->piece.length;
    visitRange(node->left.get(), nodeStart, rangeStart, rangeEnd, visitor);
    const int takeStart = std::max(rangeStart, pieceStart);
    const int takeEnd = std::min(rangeEnd, pieceEnd);
    if (takeEnd > takeStart) {
        visitor(node->piece, takeStart - pieceStart, takeEnd - takeStart);
    }
    visitRange(node->right.get(), pieceEnd, rangeStart, rangeEnd, visitor);
}

void PieceTable::visitPieces(const Node* node, const std::function<void(const Piece&)>& visitor) const
{
    if (!node) {
        return;
    }
    visitPieces(node->left.get(), visitor);
    visitor(node->piece);
    visitPieces(node->right.get(), visitor);
}

QVector<PieceTable::Piece> PieceTable::flattenedPieces() const
{
    QVector<Piece> pieces;
    pieces.reserve(pieceCount());
    visitPieces(m_root.get(), [&pieces](const Piece& piece) {
        pieces.append(piece);
    });
    return pieces;
}

void PieceTable::rebuildFromPieces(const QVector<Piece>& pieces)
{
    m_root.reset();
    for (const Piece& piece : pieces) {
        if (piece.length > 0) {
            m_root = mergeTrees(std::move(m_root), makeNode(piece));
        }
    }
}

bool PieceTable::canCoalesce(const Piece& previous, const Piece& next) const
{
    return previous.buffer == next.buffer
        && previous.storage == next.storage
        && previous.start + previous.length == next.start;
}

const QString& PieceTable::bufferFor(const Piece& piece) const
{
    Q_ASSERT(piece.storage);
    return *piece.storage;
}

std::shared_ptr<QString> PieceTable::makeStorage(QString text,
                                                 bool accountStorage)
{
    std::shared_ptr<QString> storage =
        std::make_shared<QString>(std::move(text));
    if (accountStorage) {
        m_accountedStorageBytes += static_cast<std::size_t>(storage->capacity())
            * sizeof(QChar);
    }
    return storage;
}

void PieceTable::noteLogicalMutation(int removedLength, int createdBufferCount)
{
    ++m_storageGeneration;
    m_removedQCharsSinceCompaction += std::max(0, removedLength);
    m_createdBuffersSinceCompaction += std::max(0, createdBufferCount);
    if (m_length == 0) {
        m_removedQCharsSinceCompaction = 0;
        m_createdBuffersSinceCompaction = 0;
        m_compactionRecommended = false;
        return;
    }
    recomputeCompactionRecommendation();
}

void PieceTable::recomputeCompactionRecommendation(bool inspectWaste)
{
    if (m_compactionRecommended
        || pieceCount() > PieceCountCompactionThreshold
        || m_createdBuffersSinceCompaction > CreatedBufferCompactionThreshold) {
        m_compactionRecommended = true;
        return;
    }
    if (!inspectWaste
        && m_removedQCharsSinceCompaction < RemovedQCharsCompactionThreshold) {
        return;
    }

    const qint64 storedQChars = static_cast<qint64>(storedBufferBytes() / sizeof(QChar));
    const qint64 wastedQChars = std::max<qint64>(0, storedQChars - m_length);
    m_compactionRecommended = wastedQChars >= WastedQCharsCompactionThreshold;
    if (!m_compactionRecommended) {
        m_removedQCharsSinceCompaction = 0;
    }
}

int PieceTable::clampOffset(int offset) const
{
    return std::max(0, std::min(offset, m_length));
}

quint32 PieceTable::nextPriority()
{
    m_priorityState ^= m_priorityState << 13;
    m_priorityState ^= m_priorityState >> 17;
    m_priorityState ^= m_priorityState << 5;
    return m_priorityState;
}
