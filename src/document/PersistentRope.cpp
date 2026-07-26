#include "document/PersistentRope.h"

#include <algorithm>
#include <limits>

constexpr int PersistentRope::TargetLeafQChars;
constexpr int PersistentRope::MaximumLeafQChars;

PersistentRope::Node::Node(QString textValue,
                           quint32 priorityValue,
                           NodePtr leftValue,
                           NodePtr rightValue)
    : text(std::move(textValue))
    , priority(priorityValue)
    , left(std::move(leftValue))
    , right(std::move(rightValue))
{
    for (int i = 0; i < text.length(); ++i) {
        const QChar character = text.at(i);
        if (character == QLatin1Char('\n')) {
            lineBreakOffsets.append(i);
        }
    }
    ownLineBreaks = lineBreakOffsets.size();
    subtreeLength = PersistentRope::nodeLength(left)
        + text.length()
        + PersistentRope::nodeLength(right);
    subtreeLineBreaks = PersistentRope::nodeLineBreaks(left)
        + ownLineBreaks
        + PersistentRope::nodeLineBreaks(right);
    subtreeNodeCount = PersistentRope::nodeCount(left)
        + 1
        + PersistentRope::nodeCount(right);
}

PersistentRope::Node::Node(const Node& source,
                           NodePtr leftValue,
                           NodePtr rightValue)
    : text(source.text)
    , priority(source.priority)
    , left(std::move(leftValue))
    , right(std::move(rightValue))
    , lineBreakOffsets(source.lineBreakOffsets)
    , ownLineBreaks(source.ownLineBreaks)
{
    subtreeLength = PersistentRope::nodeLength(left)
        + text.length()
        + PersistentRope::nodeLength(right);
    subtreeLineBreaks = PersistentRope::nodeLineBreaks(left)
        + ownLineBreaks
        + PersistentRope::nodeLineBreaks(right);
    subtreeNodeCount = PersistentRope::nodeCount(left)
        + 1
        + PersistentRope::nodeCount(right);
}

PersistentRope::Snapshot::Snapshot(NodePtr root)
    : m_root(std::move(root))
{
}

int PersistentRope::Snapshot::length() const
{
    return PersistentRope::nodeLength(m_root);
}

int PersistentRope::Snapshot::lineCount() const
{
    return PersistentRope::nodeLineBreaks(m_root) + 1;
}

QString PersistentRope::Snapshot::text(int offset, int length) const
{
    return PersistentRope::text(m_root, offset, length);
}

void PersistentRope::Snapshot::forEachChunk(
    const std::function<void(int offset, const QString& text)>& visitor) const
{
    PersistentRope::visitChunks(m_root, 0, visitor);
}

PersistentRope::PersistentRope(NodePtr root, quint32 priorityState)
    : m_root(std::move(root))
    , m_priorityState(priorityState)
{
}

PersistentRope PersistentRope::fromText(const QString& text)
{
    PersistentRope result;
    result.m_root = buildText(text, result.m_priorityState);
    return result;
}

PersistentRope PersistentRope::fromChunks(const QVector<QString>& chunks)
{
    PersistentRope result;
    result.m_root = buildChunks(chunks, result.m_priorityState);
    return result;
}

PersistentRope PersistentRope::fromChunks(QVector<QString>&& chunks)
{
    PersistentRope result;
    result.m_root = buildChunks(std::move(chunks), result.m_priorityState);
    return result;
}

int PersistentRope::length() const
{
    return nodeLength(m_root);
}

int PersistentRope::lineCount() const
{
    return nodeLineBreaks(m_root) + 1;
}

bool PersistentRope::isEmpty() const
{
    return !m_root;
}

QString PersistentRope::allText() const
{
    return text(0, length());
}

QString PersistentRope::text(int offset, int length) const
{
    return text(m_root, offset, length);
}

QChar PersistentRope::charAt(int offset) const
{
    if (offset < 0 || offset >= length()) {
        return {};
    }

    NodePtr node = m_root;
    int relativeOffset = offset;
    while (node) {
        const int leftLength = nodeLength(node->left);
        if (relativeOffset < leftLength) {
            node = node->left;
            continue;
        }
        if (relativeOffset < leftLength + node->text.length()) {
            return node->text.at(relativeOffset - leftLength);
        }
        relativeOffset -= leftLength + node->text.length();
        node = node->right;
    }
    return {};
}

int PersistentRope::lineFromOffset(int offset) const
{
    return lineFromOffset(m_root, offset);
}

int PersistentRope::columnFromOffset(int offset) const
{
    const int clamped = clampOffset(m_root, offset);
    const int line = lineFromOffset(m_root, clamped);
    return clamped - lineStartOffset(m_root, line);
}

int PersistentRope::lineStartOffset(int line) const
{
    return lineStartOffset(m_root, line);
}

int PersistentRope::lineEndOffset(int line) const
{
    if (line < 0 || line >= lineCount()) {
        return length();
    }
    if (line + 1 >= lineCount()) {
        return length();
    }
    return std::max(lineStartOffset(line),
                    lineStartOffset(line + 1) - 1);
}

int PersistentRope::lineLength(int line) const
{
    if (line < 0 || line >= lineCount()) {
        return 0;
    }
    return std::max(0, lineEndOffset(line) - lineStartOffset(line));
}

int PersistentRope::offsetFromLineColumn(int line, int column) const
{
    if (lineCount() <= 0) {
        return 0;
    }
    line = std::max(0, std::min(line, lineCount() - 1));
    column = std::max(0, column);
    return std::min(lineStartOffset(line) + column, lineEndOffset(line));
}

int PersistentRope::lineBreakCount(int offset, int length) const
{
    return lineBreakCount(m_root, offset, length);
}

PersistentRope PersistentRope::replaced(int offset,
                                        int length,
                                        const QString& insertedText) const
{
    offset = clampOffset(m_root, offset);
    length = std::max(0, std::min(length, this->length() - offset));

    quint32 priorityState = m_priorityState;
    bool replacedInNode = false;
    const NodePtr direct = replaceInsideSingleNode(
        m_root, offset, length, insertedText, &replacedInNode);
    if (replacedInNode) {
        return PersistentRope(direct, priorityState);
    }

    const auto atStart = splitTree(m_root, offset);
    const auto afterRemoved = splitTree(atStart.second, length);
    const NodePtr inserted = buildText(insertedText, priorityState);
    const NodePtr withInserted =
        joinNormalized(atStart.first, inserted, priorityState);
    return PersistentRope(
        joinNormalized(withInserted, afterRemoved.second, priorityState),
        priorityState);
}

PersistentRope::Snapshot PersistentRope::snapshot() const
{
    return Snapshot(m_root);
}

void PersistentRope::forEachChunk(
    const std::function<void(int offset, const QString& text)>& visitor) const
{
    visitChunks(m_root, 0, visitor);
}

int PersistentRope::nodeCount() const
{
    return nodeCount(m_root);
}

int PersistentRope::nodeLength(const NodePtr& node)
{
    return node ? node->subtreeLength : 0;
}

int PersistentRope::nodeLineBreaks(const NodePtr& node)
{
    return node ? node->subtreeLineBreaks : 0;
}

int PersistentRope::nodeCount(const NodePtr& node)
{
    return node ? node->subtreeNodeCount : 0;
}

int PersistentRope::countLineBreaks(const QString& text,
                                    int start,
                                    int length)
{
    start = std::max(0, std::min(start, text.length()));
    length = std::max(0, std::min(length, text.length() - start));
    int count = 0;
    const int end = start + length;
    for (int i = start; i < end; ++i) {
        if (text.at(i) == QLatin1Char('\n')) {
            ++count;
        }
    }
    return count;
}

PersistentRope::NodePtr PersistentRope::makeNode(QString text,
                                                  quint32 priority,
                                                  NodePtr left,
                                                  NodePtr right)
{
    if (text.isEmpty()) {
        return mergeTrees(left, right);
    }
    return std::make_shared<const Node>(
        std::move(text), priority, std::move(left), std::move(right));
}

PersistentRope::NodePtr PersistentRope::rebuildNode(
    const NodePtr& source,
    NodePtr left,
    NodePtr right)
{
    if (!source) {
        return mergeTrees(left, right);
    }
    return std::make_shared<const Node>(
        *source, std::move(left), std::move(right));
}

PersistentRope::NodePtr PersistentRope::mergeTrees(const NodePtr& left,
                                                    const NodePtr& right)
{
    if (!left) {
        return right;
    }
    if (!right) {
        return left;
    }
    if (left->priority <= right->priority) {
        return rebuildNode(
            left, left->left, mergeTrees(left->right, right));
    }
    return rebuildNode(
        right, mergeTrees(left, right->left), right->right);
}

std::pair<PersistentRope::NodePtr, PersistentRope::NodePtr>
PersistentRope::splitTree(const NodePtr& tree, int offset)
{
    if (!tree) {
        return {};
    }
    offset = std::max(0, std::min(offset, nodeLength(tree)));
    const int leftLength = nodeLength(tree->left);
    const int ownEnd = leftLength + tree->text.length();

    if (offset < leftLength) {
        const auto split = splitTree(tree->left, offset);
        return {
            split.first,
            rebuildNode(tree, split.second, tree->right)
        };
    }
    if (offset > ownEnd) {
        const auto split = splitTree(tree->right, offset - ownEnd);
        return {
            rebuildNode(tree, tree->left, split.first),
            split.second
        };
    }
    if (offset == leftLength) {
        return {
            tree->left,
            rebuildNode(tree, {}, tree->right)
        };
    }
    if (offset == ownEnd) {
        return {
            rebuildNode(tree, tree->left, {}),
            tree->right
        };
    }

    const int localOffset = offset - leftLength;
    const QString leftText = tree->text.left(localOffset);
    const QString rightText = tree->text.mid(localOffset);
    return {
        makeNode(leftText, tree->priority, tree->left, {}),
        makeNode(rightText, tree->priority, {}, tree->right)
    };
}

const PersistentRope::Node* PersistentRope::leftmostNode(const NodePtr& tree)
{
    const Node* node = tree.get();
    while (node && node->left) {
        node = node->left.get();
    }
    return node;
}

const PersistentRope::Node* PersistentRope::rightmostNode(const NodePtr& tree)
{
    const Node* node = tree.get();
    while (node && node->right) {
        node = node->right.get();
    }
    return node;
}

PersistentRope::PopResult PersistentRope::popLeftmost(const NodePtr& tree)
{
    if (!tree) {
        return {};
    }
    if (!tree->left) {
        return { tree->right, tree->text, tree->priority };
    }
    PopResult result = popLeftmost(tree->left);
    result.tree = rebuildNode(tree, result.tree, tree->right);
    return result;
}

PersistentRope::PopResult PersistentRope::popRightmost(const NodePtr& tree)
{
    if (!tree) {
        return {};
    }
    if (!tree->right) {
        return { tree->left, tree->text, tree->priority };
    }
    PopResult result = popRightmost(tree->right);
    result.tree = rebuildNode(tree, tree->left, result.tree);
    return result;
}

PersistentRope::NodePtr PersistentRope::joinNormalized(
    const NodePtr& left,
    const NodePtr& right,
    quint32& priorityState)
{
    if (!left) {
        return right;
    }
    if (!right) {
        return left;
    }

    const Node* leftBoundary = rightmostNode(left);
    const Node* rightBoundary = leftmostNode(right);
    if (leftBoundary && rightBoundary
        && leftBoundary->text.length() + rightBoundary->text.length()
            <= MaximumLeafQChars) {
        PopResult leftResult = popRightmost(left);
        PopResult rightResult = popLeftmost(right);
        QString combined = std::move(leftResult.text);
        combined += rightResult.text;
        combined.squeeze();
        NodePtr middle = makeNode(
            std::move(combined), nextPriority(priorityState));
        return mergeTrees(
            mergeTrees(leftResult.tree, middle),
            rightResult.tree);
    }
    return mergeTrees(left, right);
}

PersistentRope::NodePtr PersistentRope::replaceInsideSingleNode(
    const NodePtr& tree,
    int offset,
    int length,
    const QString& insertedText,
    bool* replaced)
{
    if (!tree || !replaced) {
        return tree;
    }

    const int leftLength = nodeLength(tree->left);
    const int ownEnd = leftLength + tree->text.length();
    const int replacementEnd = offset + length;
    if (replacementEnd <= leftLength) {
        const NodePtr nextLeft = replaceInsideSingleNode(
            tree->left, offset, length, insertedText, replaced);
        return *replaced
            ? rebuildNode(tree, nextLeft, tree->right)
            : tree;
    }
    if (offset >= ownEnd) {
        const NodePtr nextRight = replaceInsideSingleNode(
            tree->right,
            offset - ownEnd,
            length,
            insertedText,
            replaced);
        return *replaced
            ? rebuildNode(tree, tree->left, nextRight)
            : tree;
    }
    if (offset < leftLength || replacementEnd > ownEnd) {
        return tree;
    }

    const int localOffset = offset - leftLength;
    const int nextLength =
        tree->text.length() - length + insertedText.length();
    if (nextLength <= 0 || nextLength > MaximumLeafQChars) {
        return tree;
    }

    QString nextText;
    nextText.reserve(nextLength);
    nextText.append(tree->text.constData(), localOffset);
    nextText.append(insertedText);
    const int suffixStart = localOffset + length;
    nextText.append(tree->text.constData() + suffixStart,
                    tree->text.length() - suffixStart);
    *replaced = true;
    return makeNode(
        std::move(nextText), tree->priority, tree->left, tree->right);
}

PersistentRope::NodePtr PersistentRope::buildText(
    const QString& text,
    quint32& priorityState)
{
    NodePtr result;
    for (int offset = 0; offset < text.length();
         offset += TargetLeafQChars) {
        const int take =
            std::min(TargetLeafQChars, text.length() - offset);
        QString leafText = text.mid(offset, take);
        leafText.squeeze();
        NodePtr leaf = makeNode(
            std::move(leafText), nextPriority(priorityState));
        result = joinNormalized(result, leaf, priorityState);
    }
    return result;
}

PersistentRope::NodePtr PersistentRope::buildChunks(
    const QVector<QString>& chunks,
    quint32& priorityState)
{
    NodePtr result;
    for (const QString& chunk : chunks) {
        result = joinNormalized(
            result, buildText(chunk, priorityState), priorityState);
    }
    return result;
}

PersistentRope::NodePtr PersistentRope::buildChunks(
    QVector<QString>&& chunks,
    quint32& priorityState)
{
    NodePtr result;
    for (QString& chunk : chunks) {
        NodePtr chunkTree = buildText(chunk, priorityState);
        QString().swap(chunk);
        result = joinNormalized(
            result, chunkTree, priorityState);
    }
    return result;
}

void PersistentRope::visitRange(
    const NodePtr& node,
    int nodeStart,
    int rangeStart,
    int rangeEnd,
    const std::function<void(int offset,
                             const QString& text,
                             int start,
                             int length)>& visitor)
{
    if (!node || rangeStart >= rangeEnd) {
        return;
    }

    const int leftLength = nodeLength(node->left);
    const int textStart = nodeStart + leftLength;
    const int textEnd = textStart + node->text.length();

    if (rangeStart < textStart) {
        visitRange(node->left, nodeStart,
                   rangeStart, std::min(rangeEnd, textStart), visitor);
    }
    const int overlapStart = std::max(rangeStart, textStart);
    const int overlapEnd = std::min(rangeEnd, textEnd);
    if (overlapStart < overlapEnd) {
        visitor(overlapStart,
                node->text,
                overlapStart - textStart,
                overlapEnd - overlapStart);
    }
    if (rangeEnd > textEnd) {
        visitRange(node->right, textEnd,
                   std::max(rangeStart, textEnd), rangeEnd, visitor);
    }
}

void PersistentRope::visitChunks(
    const NodePtr& node,
    int nodeStart,
    const std::function<void(int offset, const QString& text)>& visitor)
{
    if (!node) {
        return;
    }
    const int textStart = nodeStart + nodeLength(node->left);
    visitChunks(node->left, nodeStart, visitor);
    visitor(textStart, node->text);
    visitChunks(node->right, textStart + node->text.length(), visitor);
}

int PersistentRope::lineFromOffset(const NodePtr& root, int offset)
{
    offset = clampOffset(root, offset);
    NodePtr node = root;
    int relativeOffset = offset;
    int line = 0;
    while (node) {
        const int leftLength = nodeLength(node->left);
        if (relativeOffset < leftLength) {
            node = node->left;
            continue;
        }

        line += nodeLineBreaks(node->left);
        const int inText = std::min(
            node->text.length(), relativeOffset - leftLength);
        if (relativeOffset <= leftLength + node->text.length()) {
            line += static_cast<int>(std::lower_bound(
                node->lineBreakOffsets.cbegin(),
                node->lineBreakOffsets.cend(),
                inText) - node->lineBreakOffsets.cbegin());
            return line;
        }

        line += node->ownLineBreaks;
        relativeOffset -= leftLength + node->text.length();
        node = node->right;
    }
    return line;
}

int PersistentRope::lineStartOffset(const NodePtr& root, int line)
{
    const int totalLineCount = nodeLineBreaks(root) + 1;
    if (line <= 0 || !root) {
        return 0;
    }
    if (line >= totalLineCount) {
        return nodeLength(root);
    }

    const int targetBreak = line - 1;
    int breaksBefore = 0;
    int offsetBefore = 0;
    NodePtr node = root;
    while (node) {
        const int leftBreaks = nodeLineBreaks(node->left);
        const int leftLength = nodeLength(node->left);
        if (targetBreak < breaksBefore + leftBreaks) {
            node = node->left;
            continue;
        }

        breaksBefore += leftBreaks;
        offsetBefore += leftLength;
        if (targetBreak < breaksBefore + node->ownLineBreaks) {
            const int localTarget = targetBreak - breaksBefore;
            return offsetBefore + node->lineBreakOffsets.at(localTarget) + 1;
        }

        breaksBefore += node->ownLineBreaks;
        offsetBefore += node->text.length();
        node = node->right;
    }
    return nodeLength(root);
}

int PersistentRope::lineBreakCount(const NodePtr& root,
                                   int offset,
                                   int length)
{
    offset = clampOffset(root, offset);
    length = std::max(
        0, std::min(length, nodeLength(root) - offset));
    int count = 0;
    visitRange(root, 0, offset, offset + length,
               [&count](int,
                        const QString& text,
                        int start,
                        int take) {
        count += countLineBreaks(text, start, take);
    });
    return count;
}

QString PersistentRope::text(const NodePtr& root,
                             int offset,
                             int length)
{
    offset = clampOffset(root, offset);
    length = std::max(
        0, std::min(length, nodeLength(root) - offset));
    QString result;
    result.reserve(length);
    visitRange(root, 0, offset, offset + length,
               [&result](int,
                         const QString& textValue,
                         int start,
                         int take) {
        result.append(textValue.constData() + start, take);
    });
    return result;
}

int PersistentRope::clampOffset(const NodePtr& root, int offset)
{
    return std::max(0, std::min(offset, nodeLength(root)));
}

quint32 PersistentRope::nextPriority(quint32& state)
{
    state ^= state << 13U;
    state ^= state >> 17U;
    state ^= state << 5U;
    return state;
}

#ifdef QT_TESTLIB_LIB
int PersistentRope::depthForTests() const
{
    return depth(m_root);
}

bool PersistentRope::invariantsHoldForTests() const
{
    int computedLength = 0;
    int computedLineBreaks = 0;
    int computedCount = 0;
    return invariantsHold(m_root,
                          &computedLength,
                          &computedLineBreaks,
                          &computedCount);
}

int PersistentRope::depth(const NodePtr& node)
{
    return node
        ? 1 + std::max(depth(node->left), depth(node->right))
        : 0;
}

bool PersistentRope::invariantsHold(
    const NodePtr& node,
    int* length,
    int* lineBreaks,
    int* count)
{
    if (!node) {
        *length = 0;
        *lineBreaks = 0;
        *count = 0;
        return true;
    }

    int leftLength = 0;
    int leftBreaks = 0;
    int leftCount = 0;
    int rightLength = 0;
    int rightBreaks = 0;
    int rightCount = 0;
    if (!invariantsHold(node->left,
                        &leftLength,
                        &leftBreaks,
                        &leftCount)
        || !invariantsHold(node->right,
                           &rightLength,
                           &rightBreaks,
                           &rightCount)) {
        return false;
    }
    if (node->text.isEmpty()
        || node->text.length() > MaximumLeafQChars
        || (node->left && node->left->priority < node->priority)
        || (node->right && node->right->priority < node->priority)) {
        return false;
    }

    const int ownBreaks =
        countLineBreaks(node->text, 0, node->text.length());
    *length = leftLength + node->text.length() + rightLength;
    *lineBreaks = leftBreaks + ownBreaks + rightBreaks;
    *count = leftCount + 1 + rightCount;

    return node->ownLineBreaks == ownBreaks
        && node->lineBreakOffsets.size() == ownBreaks
        && node->subtreeLength == *length
        && node->subtreeLineBreaks == *lineBreaks
        && node->subtreeNodeCount == *count;
}
#endif
