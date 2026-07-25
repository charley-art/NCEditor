#include "document/DocumentModel.h"

#include "editing/EditorLimits.h"

#include <QFileInfo>

#include <algorithm>
#include <limits>
#include <utility>

namespace {

QVector<QPair<int, int>> normalizeRanges(const QVector<QPair<int, int>>& ranges, int documentLength)
{
    QVector<QPair<int, int>> normalized;
    normalized.reserve(ranges.size());
    for (const QPair<int, int>& range : ranges) {
        const int offset = std::max(0, std::min(range.first, documentLength));
        const int length = std::max(0, std::min(range.second, documentLength - offset));
        if (length > 0) {
            normalized.append(qMakePair(offset, length));
        }
    }
    std::sort(normalized.begin(), normalized.end(), [](const QPair<int, int>& lhs, const QPair<int, int>& rhs) {
        return lhs.first < rhs.first;
    });
    return normalized;
}

bool sliceContainsNewline(const TextSlice& slice)
{
    if (slice.lineStartsKnown) {
        return !slice.relativeLineStarts.isEmpty();
    }
    for (const TextSliceSpan& span : slice.spans) {
        const int start = std::max(0, std::min(span.start, span.buffer.length()));
        const int length = std::max(0, std::min(span.length, span.buffer.length() - start));
        for (int i = 0; i < length; ++i) {
            if (span.buffer.at(start + i) == QLatin1Char('\n')) {
                return true;
            }
        }
    }
    return false;
}

ChangeSet aggregateRangeChange(const QVector<QPair<int, int>>& ranges,
                               int tailCoverage,
                               const QString& insertedText,
                               int revision,
                               int firstAffectedLine,
                               int lastAffectedLine,
                               int lineDelta,
                               bool lineStructureChanged)
{
    ChangeSet changes;
    changes.revision = revision;
    if (ranges.isEmpty()) {
        return changes;
    }

    const int firstOffset = ranges.first().first;
    const QPair<int, int> lastRange = ranges.last();
    changes.offset = firstOffset;
    changes.removedLength = std::max(0, lastRange.first + tailCoverage - firstOffset);
    changes.insertedText = insertedText;
    changes.firstAffectedLine = firstAffectedLine;
    changes.lastAffectedLine = lastAffectedLine;
    changes.lineDelta = lineDelta;
    changes.lineStructureChanged = lineStructureChanged;
    return changes;
}

}

DocumentModel::DocumentModel(QObject* parent)
    : QObject(parent)
{
}

bool DocumentModel::initialize(LoadedDocument loaded, QString* errorMessage)
{
    if (!validateInitialDocument(loaded, errorMessage)) {
        return false;
    }
    m_filePath = loaded.filePath;
    m_displayName = loaded.displayName.isEmpty()
        ? QFileInfo(loaded.filePath).fileName()
        : loaded.displayName;
    m_encoding = loaded.encoding;
    m_lineEnding = loaded.lineEnding;
    if (!loaded.chunks.isEmpty()) {
        QVector<QString> chunks;
        chunks.reserve(loaded.chunks.size());
        for (TextChunk& chunk : loaded.chunks) {
            chunks.append(std::move(chunk.text));
        }
        m_text = PersistentRope::fromChunks(std::move(chunks));
    } else {
        m_text = PersistentRope::fromText(loaded.text);
    }
    m_revision = 0;
    m_savedRevision = 0;
    m_contentStateId = 0;
    m_savedContentStateId = 0;
    m_nextContentStateId = 1;
    m_preparedContentStateId = -1;
    if (estimatedMemoryBytes()
        > static_cast<std::size_t>(EditorLimits::MaximumDocumentMemoryBytes)) {
        m_text = PersistentRope();
        if (errorMessage) {
            *errorMessage = QStringLiteral("无法打开文件：文档内存超过100 MiB限制。");
        }
        return false;
    }
    emit dirtyChanged();
    return true;
}

int DocumentModel::length() const
{
    return m_text.length();
}

int DocumentModel::lineCount() const
{
    return m_text.lineCount();
}

int DocumentModel::revision() const
{
    return m_revision;
}

int DocumentModel::savedRevision() const
{
    return m_savedRevision;
}

int DocumentModel::contentStateId() const
{
    return m_contentStateId;
}

int DocumentModel::savedContentStateId() const
{
    return m_savedContentStateId;
}

QString DocumentModel::filePath() const
{
    return m_filePath;
}

QString DocumentModel::fileName() const
{
    return m_displayName;
}

void DocumentModel::setFilePath(const QString& filePath)
{
    m_filePath = filePath;
    if (!filePath.isEmpty()) {
        m_displayName = QFileInfo(filePath).fileName();
    }
}

QString DocumentModel::encoding() const
{
    return m_encoding;
}

QString DocumentModel::lineEnding() const
{
    return m_lineEnding;
}

bool DocumentModel::isDirty() const
{
    return m_contentStateId != m_savedContentStateId;
}

QString DocumentModel::allText() const
{
    return m_text.allText();
}

QString DocumentModel::text(int offset, int length) const
{
    offset = clampOffset(offset);
    length = std::max(0, std::min(length, m_text.length() - offset));
    return m_text.text(offset, length);
}

TextSlice DocumentModel::slice(int offset, int length, bool includeLineStarts) const
{
    offset = clampOffset(offset);
    length = std::max(0, std::min(length, m_text.length() - offset));
    return m_text.slice(offset, length, includeLineStarts);
}

QString DocumentModel::lineText(int line) const
{
    const int start = lineStartOffset(line);
    return m_text.text(start, lineEndOffset(line) - start);
}

QString DocumentModel::lineTextRange(int line, int firstColumn, int maxLength) const
{
    const int start = lineStartOffset(line);
    const int length = lineEndOffset(line) - start;
    firstColumn = std::max(0, std::min(firstColumn, length));
    maxLength = std::max(0, std::min(maxLength, length - firstColumn));
    return m_text.text(start + firstColumn, maxLength);
}

int DocumentModel::lineStartOffset(int line) const
{
    return m_text.lineStartOffset(line);
}

int DocumentModel::lineEndOffset(int line) const
{
    return m_text.lineEndOffset(line);
}

int DocumentModel::lineLength(int line) const
{
    return lineEndOffset(line) - lineStartOffset(line);
}

void DocumentModel::forEachChunk(const std::function<void(int offset, const QString& text)>& visitor) const
{
    m_text.forEachChunk(visitor);
}

int DocumentModel::lineFromOffset(int offset) const
{
    return m_text.lineFromOffset(clampOffset(offset));
}

int DocumentModel::columnFromOffset(int offset) const
{
    return m_text.columnFromOffset(clampOffset(offset));
}

int DocumentModel::offsetFromLineColumn(int line, int column) const
{
    return m_text.offsetFromLineColumn(line, column);
}

int DocumentModel::lineBreakCount(int offset, int length) const
{
    offset = clampOffset(offset);
    length = std::max(0, std::min(length, m_text.length() - offset));
    return m_text.lineBreakCount(offset, length);
}

DocumentMutationResult DocumentModel::replace(int offset, int length, const QString& text)
{
    offset = clampOffset(offset);
    length = std::max(0, std::min(length, m_text.length() - offset));
    const int firstAffectedLine = m_text.lineFromOffset(offset);
    const int lastAffectedLine = m_text.lineFromOffset(offset + length);
    const int removedLineBreaks = lastAffectedLine - firstAffectedLine;
    PersistentRope candidate = m_text.replaced(offset, length, text);
    QString errorMessage;
    if (!validateCandidate(candidate, text.isEmpty(), &errorMessage)) {
        return rejectedMutation(errorMessage);
    }

    const bool wasDirty = isDirty();
    const bool lineStructureChanged = text.contains(QLatin1Char('\n')) || removedLineBreaks > 0;
    const int oldLineCount = m_text.lineCount();
    m_text = std::move(candidate);
    const int lineDelta = m_text.lineCount() - oldLineCount;
    ++m_revision;
    advanceContentState();

    ChangeSet changes;
    changes.offset = offset;
    changes.removedLength = length;
    changes.insertedText = text;
    changes.revision = m_revision;
    changes.firstAffectedLine = firstAffectedLine;
    changes.lastAffectedLine = lastAffectedLine;
    changes.lineDelta = lineDelta;
    changes.lineStructureChanged = lineStructureChanged;

    emit changed(changes);
    if (wasDirty != isDirty()) {
        emit dirtyChanged();
    }
    return {changes, QString(), true};
}

DocumentMutationResult DocumentModel::replaceWithSlice(int offset,
                                                       int length,
                                                       const TextSlice& text)
{
    offset = clampOffset(offset);
    length = std::max(0, std::min(length, m_text.length() - offset));
    const int firstAffectedLine = m_text.lineFromOffset(offset);
    const int lastAffectedLine = m_text.lineFromOffset(offset + length);
    const int removedLineBreaks = lastAffectedLine - firstAffectedLine;
    PersistentRope candidate = m_text.replacedWithSlice(offset, length, text);
    QString errorMessage;
    if (!validateCandidate(candidate, text.isEmpty(), &errorMessage)) {
        return rejectedMutation(errorMessage);
    }

    const bool wasDirty = isDirty();
    const bool lineStructureChanged = sliceContainsNewline(text) || removedLineBreaks > 0;
    const int oldLineCount = m_text.lineCount();
    m_text = std::move(candidate);
    const int lineDelta = m_text.lineCount() - oldLineCount;
    ++m_revision;
    advanceContentState();

    ChangeSet changes;
    changes.offset = offset;
    changes.removedLength = length;
    changes.revision = m_revision;
    changes.firstAffectedLine = firstAffectedLine;
    changes.lastAffectedLine = lastAffectedLine;
    changes.lineDelta = lineDelta;
    changes.lineStructureChanged = lineStructureChanged;

    emit changed(changes);
    if (wasDirty != isDirty()) {
        emit dirtyChanged();
    }
    return {changes, QString(), true};
}

DocumentMutationResult DocumentModel::replaceRanges(
    const QVector<QPair<int, int>>& ranges,
    const QString& text)
{
    const QVector<QPair<int, int>> normalized = normalizeRanges(ranges, m_text.length());
    if (normalized.isEmpty()) {
        return rejectedMutation(QStringLiteral("没有可修改的文档范围。"));
    }

    PersistentRope candidate = m_text;
    for (int i = normalized.size() - 1; i >= 0; --i) {
        candidate = candidate.replaced(
            normalized.at(i).first, normalized.at(i).second, text);
    }
    QString errorMessage;
    if (!validateCandidate(candidate, text.isEmpty(), &errorMessage)) {
        return rejectedMutation(errorMessage);
    }

    const bool wasDirty = isDirty();
    const int firstAffectedLine = m_text.lineFromOffset(normalized.first().first);
    const QPair<int, int>& lastRange = normalized.last();
    const int lastAffectedLine = m_text.lineFromOffset(
        lastRange.first + lastRange.second);
    bool removesLineBreak = false;
    for (const QPair<int, int>& range : normalized) {
        if (m_text.lineFromOffset(range.first + range.second)
            != m_text.lineFromOffset(range.first)) {
            removesLineBreak = true;
            break;
        }
    }
    const bool lineStructureChanged = text.contains(QLatin1Char('\n')) || removesLineBreak;
    const int oldLineCount = m_text.lineCount();
    m_text = std::move(candidate);
    const int lineDelta = m_text.lineCount() - oldLineCount;
    ++m_revision;
    advanceContentState();

    const int tailCoverage = std::max(normalized.last().second, text.length());
    ChangeSet changes = aggregateRangeChange(normalized, tailCoverage, text, m_revision,
                                              firstAffectedLine, lastAffectedLine,
                                              lineDelta,
                                              lineStructureChanged);

    emit changed(changes);
    if (wasDirty != isDirty()) {
        emit dirtyChanged();
    }
    return {changes, QString(), true};
}

DocumentMutationResult DocumentModel::replaceRangesWithSlices(
    const QVector<QPair<int, int>>& ranges,
    const QVector<TextSlice>& texts)
{
    struct RangeSlice {
        QPair<int, int> range;
        TextSlice text;
    };

    QVector<RangeSlice> replacements;
    const int inputCount = std::min(ranges.size(), texts.size());
    replacements.reserve(inputCount);
    for (int i = 0; i < inputCount; ++i) {
        const int offset = clampOffset(ranges.at(i).first);
        const int length = std::max(
            0, std::min(ranges.at(i).second, m_text.length() - offset));
        if (length == 0 && texts.at(i).length() == 0) {
            continue;
        }

        RangeSlice replacement;
        replacement.range = qMakePair(offset, length);
        replacement.text = texts.at(i);
        replacements.append(replacement);
    }
    std::sort(replacements.begin(), replacements.end(), [](const RangeSlice& lhs, const RangeSlice& rhs) {
        return lhs.range.first < rhs.range.first;
    });

    if (replacements.isEmpty()) {
        return rejectedMutation(QStringLiteral("没有可修改的文档范围。"));
    }

    QVector<QPair<int, int>> normalized;
    normalized.reserve(replacements.size());
    QVector<TextSlice> insertedTexts;
    insertedTexts.reserve(replacements.size());
    for (const RangeSlice& replacement : replacements) {
        normalized.append(replacement.range);
        insertedTexts.append(replacement.text);
    }
    PersistentRope candidate = m_text;
    bool deletionOnly = true;
    for (int i = normalized.size() - 1; i >= 0; --i) {
        const TextSlice& inserted = insertedTexts.at(i);
        candidate = candidate.replacedWithSlice(
            normalized.at(i).first, normalized.at(i).second, inserted);
        deletionOnly = deletionOnly && inserted.isEmpty();
    }
    QString errorMessage;
    if (!validateCandidate(candidate, deletionOnly, &errorMessage)) {
        return rejectedMutation(errorMessage);
    }

    const bool wasDirty = isDirty();
    const int firstAffectedLine = m_text.lineFromOffset(normalized.first().first);
    const QPair<int, int>& lastRange = normalized.last();
    const int lastAffectedLine = m_text.lineFromOffset(
        lastRange.first + lastRange.second);
    bool lineStructureChanged = false;
    for (int i = 0; i < normalized.size(); ++i) {
        const QPair<int, int>& range = normalized.at(i);
        if (sliceContainsNewline(insertedTexts.at(i))
            || m_text.lineFromOffset(range.first + range.second)
                != m_text.lineFromOffset(range.first)) {
            lineStructureChanged = true;
            break;
        }
    }
    const int oldLineCount = m_text.lineCount();
    m_text = std::move(candidate);
    const int lineDelta = m_text.lineCount() - oldLineCount;
    ++m_revision;
    advanceContentState();

    const int tailCoverage = std::max(replacements.last().range.second, replacements.last().text.length());
    ChangeSet changes = aggregateRangeChange(normalized, tailCoverage, QString(), m_revision,
                                              firstAffectedLine, lastAffectedLine,
                                              lineDelta,
                                              lineStructureChanged);

    emit changed(changes);
    if (wasDirty != isDirty()) {
        emit dirtyChanged();
    }
    return {changes, QString(), true};
}

std::size_t DocumentModel::estimatedMemoryBytes() const
{
    return sizeof(DocumentModel)
        + m_text.estimatedMemoryBytes()
        + static_cast<std::size_t>(m_filePath.capacity()) * sizeof(QChar)
        + static_cast<std::size_t>(m_displayName.capacity()) * sizeof(QChar)
        + static_cast<std::size_t>(m_encoding.capacity()) * sizeof(QChar)
        + static_cast<std::size_t>(m_lineEnding.capacity()) * sizeof(QChar);
}

TextSnapshot DocumentModel::createSnapshot() const
{
    TextSnapshot snapshot;
    snapshot.filePath = m_filePath;
    snapshot.content = m_text.snapshot();
    snapshot.encoding = m_encoding;
    snapshot.lineEnding = m_lineEnding;
    snapshot.revision = m_revision;
    snapshot.contentStateId = m_contentStateId;
    return snapshot;
}

TextSnapshot DocumentModel::createSearchSnapshot() const
{
    return createSnapshot();
}

void DocumentModel::markSaved(int savedRevision)
{
    if (savedRevision == m_revision) {
        markSaved(savedRevision, m_contentStateId);
    }
}

void DocumentModel::markSaved(int savedRevision, int savedContentStateId)
{
    if (savedRevision < m_savedRevision || savedRevision > m_revision || savedContentStateId < 0) {
        return;
    }
    const bool wasDirty = isDirty();
    m_savedRevision = savedRevision;
    m_savedContentStateId = savedContentStateId;
    if (wasDirty != isDirty()) {
        emit dirtyChanged();
    }
}

void DocumentModel::prepareContentState(int contentStateId)
{
    m_preparedContentStateId = contentStateId;
}

void DocumentModel::advanceContentState()
{
    if (m_preparedContentStateId >= 0) {
        m_contentStateId = m_preparedContentStateId;
        m_preparedContentStateId = -1;
        return;
    }
    m_contentStateId = m_nextContentStateId++;
}

int DocumentModel::clampOffset(int offset) const
{
    return std::max(0, std::min(offset, m_text.length()));
}

bool DocumentModel::validateInitialDocument(const LoadedDocument& loaded,
                                            QString* errorMessage) const
{
    qint64 textBytes = EditorLimits::utf16Bytes(loaded.text.length());
    qint64 textLength = loaded.text.length();
    qint64 lineCount = 1;
    if (!loaded.chunks.isEmpty()) {
        textBytes = 0;
        textLength = 0;
        for (const TextChunk& chunk : loaded.chunks) {
            textBytes += EditorLimits::utf16Bytes(chunk.text.length());
            textLength += chunk.text.length();
        }
    }
    qint64 lineBreaks = loaded.text.count(QLatin1Char('\n'));
    for (const TextChunk& chunk : loaded.chunks) {
        lineBreaks += chunk.text.count(QLatin1Char('\n'));
    }
    lineCount += lineBreaks;

    if (textLength > std::numeric_limits<int>::max()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral(
                "无法打开文件：文档长度超过内部位置上限。");
        }
        return false;
    }

    const qint64 leafCount = std::max<qint64>(
        1, (textLength + 8191) / 8192);
    const qint64 estimatedBytes = textBytes
        + leafCount * 128
        + 4096;
    if (lineCount > EditorLimits::MaximumLineCount) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("无法打开文件：文档行数超过500万行限制。");
        }
        return false;
    }
    if (estimatedBytes > EditorLimits::MaximumDocumentMemoryBytes) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("无法打开文件：文档内存超过100 MiB限制。");
        }
        return false;
    }
    return true;
}

bool DocumentModel::validateCandidate(const PersistentRope& candidate,
                                      bool deletionOnly,
                                      QString* errorMessage) const
{
    if (candidate.lineCount() > EditorLimits::MaximumLineCount) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("操作被拒绝：文档不能超过500万行。");
        }
        return false;
    }
    if (deletionOnly) {
        return true;
    }

    const std::size_t candidateBytes = sizeof(DocumentModel)
        + candidate.estimatedMemoryBytes()
        + static_cast<std::size_t>(m_filePath.capacity()) * sizeof(QChar)
        + static_cast<std::size_t>(m_displayName.capacity()) * sizeof(QChar)
        + static_cast<std::size_t>(m_encoding.capacity()) * sizeof(QChar)
        + static_cast<std::size_t>(m_lineEnding.capacity()) * sizeof(QChar);
    if (candidateBytes
        > static_cast<std::size_t>(EditorLimits::MaximumDocumentMemoryBytes)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("操作被拒绝：文档内存将超过100 MiB限制。");
        }
        return false;
    }
    return true;
}

DocumentMutationResult DocumentModel::rejectedMutation(
    const QString& errorMessage)
{
    m_preparedContentStateId = -1;
    DocumentMutationResult result;
    result.changes.revision = m_revision;
    result.errorMessage = errorMessage;
    return result;
}
