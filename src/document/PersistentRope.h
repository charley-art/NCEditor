#pragma once

#include "document/TextSlice.h"

#include <QString>
#include <QVector>

#include <cstddef>
#include <functional>
#include <memory>
#include <utility>

class PersistentRope {
private:
    struct Node;
    using NodePtr = std::shared_ptr<const Node>;

public:
    class Snapshot {
    public:
        Snapshot() = default;

        int length() const;
        int lineCount() const;
        QString text(int offset, int length) const;
        TextSlice slice(int offset, int length,
                        bool includeLineStarts = true) const;
        void forEachChunk(
            const std::function<void(int offset, const QString& text)>& visitor) const;

    private:
        explicit Snapshot(NodePtr root);

        NodePtr m_root;

        friend class PersistentRope;
    };

    PersistentRope() = default;

    static PersistentRope fromText(const QString& text);
    static PersistentRope fromChunks(const QVector<QString>& chunks);
    static PersistentRope fromChunks(QVector<QString>&& chunks);

    int length() const;
    int lineCount() const;
    bool isEmpty() const;
    QString allText() const;
    QString text(int offset, int length) const;
    TextSlice slice(int offset, int length,
                    bool includeLineStarts = true) const;
    QChar charAt(int offset) const;

    int lineFromOffset(int offset) const;
    int columnFromOffset(int offset) const;
    int lineStartOffset(int line) const;
    int lineEndOffset(int line) const;
    int lineLength(int line) const;
    int offsetFromLineColumn(int line, int column) const;
    int lineBreakCount(int offset, int length) const;

    PersistentRope replaced(int offset, int length,
                            const QString& insertedText) const;
    PersistentRope replacedWithSlice(int offset, int length,
                                     const TextSlice& insertedText) const;

    Snapshot snapshot() const;
    void forEachChunk(
        const std::function<void(int offset, const QString& text)>& visitor) const;

    std::size_t estimatedMemoryBytes() const;
    std::size_t storedTextBytes() const;
    int nodeCount() const;

#ifdef QT_TESTLIB_LIB
    int depthForTests() const;
    bool invariantsHoldForTests() const;
#endif

private:
    struct Node {
        Node(QString textValue,
             quint32 priorityValue,
             NodePtr leftValue,
             NodePtr rightValue);

        QString text;
        quint32 priority = 0;
        NodePtr left;
        NodePtr right;
        int ownLineBreaks = 0;
        int subtreeLength = 0;
        int subtreeLineBreaks = 0;
        int subtreeNodeCount = 1;
        std::size_t subtreeMemoryBytes = 0;
        std::size_t subtreeTextBytes = 0;
    };

    struct PopResult {
        NodePtr tree;
        QString text;
        quint32 priority = 0;
    };

    explicit PersistentRope(NodePtr root, quint32 priorityState);

    static constexpr int TargetLeafQChars = 4096;
    static constexpr int MaximumLeafQChars = 8192;

    static int nodeLength(const NodePtr& node);
    static int nodeLineBreaks(const NodePtr& node);
    static int nodeCount(const NodePtr& node);
    static std::size_t nodeMemoryBytes(const NodePtr& node);
    static std::size_t nodeTextBytes(const NodePtr& node);
    static int countLineBreaks(const QString& text, int start, int length);

    static NodePtr makeNode(QString text,
                            quint32 priority,
                            NodePtr left = {},
                            NodePtr right = {});
    static NodePtr mergeTrees(const NodePtr& left, const NodePtr& right);
    static std::pair<NodePtr, NodePtr> splitTree(const NodePtr& tree, int offset);
    static const Node* leftmostNode(const NodePtr& tree);
    static const Node* rightmostNode(const NodePtr& tree);
    static PopResult popLeftmost(const NodePtr& tree);
    static PopResult popRightmost(const NodePtr& tree);
    static NodePtr joinNormalized(const NodePtr& left,
                                  const NodePtr& right,
                                  quint32& priorityState);
    static NodePtr buildText(const QString& text, quint32& priorityState);
    static NodePtr buildChunks(const QVector<QString>& chunks,
                               quint32& priorityState);
    static NodePtr buildChunks(QVector<QString>&& chunks,
                               quint32& priorityState);

    static void visitRange(
        const NodePtr& node,
        int nodeStart,
        int rangeStart,
        int rangeEnd,
        const std::function<void(int offset,
                                 const QString& text,
                                 int start,
                                 int length)>& visitor);
    static void visitChunks(
        const NodePtr& node,
        int nodeStart,
        const std::function<void(int offset, const QString& text)>& visitor);

    static int lineFromOffset(const NodePtr& root, int offset);
    static int lineStartOffset(const NodePtr& root, int line);
    static int lineBreakCount(const NodePtr& root, int offset, int length);
    static QString text(const NodePtr& root, int offset, int length);
    static TextSlice slice(const NodePtr& root, int offset, int length,
                           bool includeLineStarts);
    static int clampOffset(const NodePtr& root, int offset);
    static quint32 nextPriority(quint32& state);

#ifdef QT_TESTLIB_LIB
    static int depth(const NodePtr& node);
    static bool invariantsHold(const NodePtr& node,
                               int* length,
                               int* lineBreaks,
                               int* count,
                               std::size_t* memoryBytes,
                               std::size_t* textBytes);
#endif

    NodePtr m_root;
    quint32 m_priorityState = 0x9e3779b9U;
};
