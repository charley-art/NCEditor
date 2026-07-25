#pragma once

#include "document/StorageCompactionCandidate.h"
#include "document/TextSlice.h"

#include <QString>
#include <QVector>

#include <cstddef>
#include <functional>
#include <memory>

class PieceTable {
public:
    enum class BufferKind {
        Original,
        Add,
        Shared
    };

    struct Piece {
        BufferKind buffer = BufferKind::Original;
        std::shared_ptr<QString> storage;
        int start = 0;
        int length = 0;
    };

    void setText(const QString& text);
    void setTextChunks(const QVector<QString>& chunks);
    void setTextChunks(QVector<QString>&& chunks);
    int length() const;
    QString allText() const;
    QString text(int offset, int length) const;
    TextSlice slice(int offset, int length) const;
    QChar charAt(int offset) const;
    void replace(int offset, int length, const QString& insertedText);
    void replaceWithSlice(int offset, int length, const TextSlice& insertedText);
    bool compactionRecommended() const noexcept;
    quint64 storageGeneration() const noexcept;
    PreparedStorageCompactionCandidate selectCompactionCandidate(
        int maximumLength) const;
    bool commitCompactionCandidate(MaterializedStorageCompactionCandidate candidate);
    void finishCompaction();
    std::size_t storedBufferBytes() const;
    std::size_t estimatedMemoryBytes() const;
    qint64 additionalStorageBytes(const TextSlice& slice) const;
    int storedBufferCount() const;
    int pieceCount() const;

    void forEachPiece(const std::function<void(const QString& buffer, int start, int length)>& visitor) const;
    void forEachChunk(const std::function<void(int offset, const QString& text)>& visitor) const;
    void forEachSpan(const std::function<void(int offset, const QString& buffer, int start, int length)>& visitor) const;

private:
    struct Node {
        Piece piece;
        quint32 priority = 0;
        int subtreeLength = 0;
        int subtreeCount = 1;
        std::unique_ptr<Node> left;
        std::unique_ptr<Node> right;
    };

    using NodePtr = std::unique_ptr<Node>;

    static int nodeLength(const NodePtr& node);
    static int nodeCount(const NodePtr& node);
    static void updateNode(Node* node);
    static NodePtr mergeTrees(NodePtr left, NodePtr right);
    static const Node* leftmostNode(const Node* node);
    static const Node* rightmostNode(const Node* node);
    static Piece takeLeftmost(NodePtr& tree);
    static Piece takeRightmost(NodePtr& tree);

    NodePtr makeNode(const Piece& piece);
    void splitTree(NodePtr tree, int offset, NodePtr& left, NodePtr& right);
    NodePtr joinTrees(NodePtr left, NodePtr right);
    bool tryAppendToRightmost(Node* node, const QString& insertedText);
    void visitRange(const Node* node,
                    int nodeStart,
                    int rangeStart,
                    int rangeEnd,
                    const std::function<void(const Piece&, int, int)>& visitor) const;
    void visitPieces(const Node* node, const std::function<void(const Piece&)>& visitor) const;
    QVector<Piece> flattenedPieces() const;
    void rebuildFromPieces(const QVector<Piece>& pieces);
    bool canCoalesce(const Piece& previous, const Piece& next) const;
    const QString& bufferFor(const Piece& piece) const;
    std::shared_ptr<QString> makeStorage(QString text, bool accountStorage = true);
    void noteLogicalMutation(int removedLength, int createdBufferCount);
    void recomputeCompactionRecommendation(bool inspectWaste = false);
    int clampOffset(int offset) const;
    quint32 nextPriority();

private:
    static constexpr int PieceCountCompactionThreshold = 8192;
    static constexpr int CreatedBufferCompactionThreshold = 1024;
    static constexpr qint64 RemovedQCharsCompactionThreshold = 512 * 1024;
    static constexpr qint64 WastedQCharsCompactionThreshold = 256 * 1024;

    NodePtr m_root;
    int m_length = 0;
    quint32 m_priorityState = 0x9e3779b9U;
    quint64 m_storageGeneration = 0;
    qint64 m_removedQCharsSinceCompaction = 0;
    int m_createdBuffersSinceCompaction = 0;
    bool m_compactionRecommended = false;
    std::size_t m_accountedStorageBytes = 0;
};
