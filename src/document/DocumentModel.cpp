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
        m_pieceTable.setTextChunks(std::move(chunks));
        if (loaded.lineStarts.isEmpty()) {
            rebuildLineIndex();
        } else {
            m_lineIndex.adoptLineStarts(std::move(loaded.lineStarts));
        }
    } else {
        m_pieceTable.setText(loaded.text);
        rebuildLineIndex();
    }
    m_revision = 0;
    m_savedRevision = 0;
    m_contentStateId = 0;
    m_savedContentStateId = 0;
    m_nextContentStateId = 1;
    m_preparedContentStateId = -1;
    if (estimatedMemoryBytes()
        > static_cast<std::size_t>(EditorLimits::MaximumDocumentMemoryBytes)) {
        m_pieceTable.setText(QString());
        m_lineIndex.reset();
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
    return m_pieceTable.length();
}

int DocumentModel::lineCount() const
{
    return m_lineIndex.lineCount();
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
    return m_pieceTable.allText();
}

QString DocumentModel::text(int offset, int length) const
{
    offset = clampOffset(offset);
    length = std::max(0, std::min(length, m_pieceTable.length() - offset));
    return m_pieceTable.text(offset, length);
}

TextSlice DocumentModel::slice(int offset, int length, bool includeLineStarts) const
{
    offset = clampOffset(offset);
    length = std::max(0, std::min(length, m_pieceTable.length() - offset));
    TextSlice result = m_pieceTable.slice(offset, length);
    if (includeLineStarts) {
        result.relativeLineStarts = m_lineIndex.relativeLineStartsForRange(offset, length);
        result.lineStartsKnown = true;
    }
    return result;
}

QString DocumentModel::lineText(int line) const
{
    const int start = lineStartOffset(line);
    return m_pieceTable.text(start, lineEndOffset(line) - start);
}

QString DocumentModel::lineTextRange(int line, int firstColumn, int maxLength) const
{
    const int start = lineStartOffset(line);
    const int length = lineEndOffset(line) - start;
    firstColumn = std::max(0, std::min(firstColumn, length));
    maxLength = std::max(0, std::min(maxLength, length - firstColumn));
    return m_pieceTable.text(start + firstColumn, maxLength);
}

int DocumentModel::lineStartOffset(int line) const
{
    line = std::max(0, std::min(line, m_lineIndex.lineCount() - 1));
    return m_lineIndex.lineStart(line);
}

int DocumentModel::lineEndOffset(int line) const
{
    line = std::max(0, std::min(line, m_lineIndex.lineCount() - 1));
    const int start = m_lineIndex.lineStart(line);
    int end = m_lineIndex.nextLineStart(line, m_pieceTable.length());
    if (end > start && m_pieceTable.charAt(end - 1) == QLatin1Char('\n')) {
        --end;
    }
    return end;
}

int DocumentModel::lineLength(int line) const
{
    return lineEndOffset(line) - lineStartOffset(line);
}

void DocumentModel::forEachChunk(const std::function<void(int offset, const QString& text)>& visitor) const
{
    m_pieceTable.forEachChunk(visitor);
}

int DocumentModel::lineFromOffset(int offset) const
{
    return m_lineIndex.lineFromOffset(clampOffset(offset));
}

int DocumentModel::columnFromOffset(int offset) const
{
    return m_lineIndex.columnFromOffset(clampOffset(offset));
}

int DocumentModel::offsetFromLineColumn(int line, int column) const
{
    line = std::max(0, std::min(line, m_lineIndex.lineCount() - 1));
    const int start = lineStartOffset(line);
    const int end = lineEndOffset(line);
    return std::max(start, std::min(start + std::max(0, column), end));
}

int DocumentModel::lineBreakCount(int offset, int length) const
{
    offset = clampOffset(offset);
    length = std::max(0, std::min(length, m_pieceTable.length() - offset));
    return m_lineIndex.lineBreakCountForRange(offset, length);
}

DocumentMutationResult DocumentModel::replace(int offset, int length, const QString& text)
{
    offset = clampOffset(offset);
    length = std::max(0, std::min(length, m_pieceTable.length() - offset));
    const int firstAffectedLine = m_lineIndex.lineFromOffset(offset);
    const int lastAffectedLine = m_lineIndex.lineFromOffset(offset + length);
    const int removedLineBreaks = lastAffectedLine - firstAffectedLine;
    const int insertedLineBreaks = text.count(QLatin1Char('\n'));
    QString errorMessage;
    if (!validateMutation(length,
                          text.length(),
                          removedLineBreaks,
                          insertedLineBreaks,
                          static_cast<qint64>(text.length()) * sizeof(QChar),
                          text.isEmpty() ? 0 : 1,
                          &errorMessage)) {
        return rejectedMutation(errorMessage);
    }

    const bool wasDirty = isDirty();
    const bool lineStructureChanged = text.contains(QLatin1Char('\n')) || removedLineBreaks > 0;
    const int oldLineCount = m_lineIndex.lineCount();
    m_pieceTable.replace(offset, length, text);
    m_lineIndex.replace(offset, length, text);
    const int lineDelta = m_lineIndex.lineCount() - oldLineCount;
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
    length = std::max(0, std::min(length, m_pieceTable.length() - offset));
    const int firstAffectedLine = m_lineIndex.lineFromOffset(offset);
    const int lastAffectedLine = m_lineIndex.lineFromOffset(offset + length);
    const int removedLineBreaks = lastAffectedLine - firstAffectedLine;
    const int insertedLineBreaks = text.lineBreakCount();
    QString errorMessage;
    if (!validateMutation(length,
                          text.length(),
                          removedLineBreaks,
                          insertedLineBreaks,
                          m_pieceTable.additionalStorageBytes(text),
                          text.spans.size(),
                          &errorMessage)) {
        return rejectedMutation(errorMessage);
    }

    const bool wasDirty = isDirty();
    const bool lineStructureChanged = sliceContainsNewline(text) || removedLineBreaks > 0;
    const int oldLineCount = m_lineIndex.lineCount();
    m_pieceTable.replaceWithSlice(offset, length, text);
    m_lineIndex.replace(offset, length, text);
    const int lineDelta = m_lineIndex.lineCount() - oldLineCount;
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
    const QVector<QPair<int, int>> normalized = normalizeRanges(ranges, m_pieceTable.length());
    if (normalized.isEmpty()) {
        return rejectedMutation(QStringLiteral("没有可修改的文档范围。"));
    }

    qint64 removedLength = 0;
    qint64 removedLineBreaks = 0;
    for (const QPair<int, int>& range : normalized) {
        removedLength += range.second;
        removedLineBreaks += m_lineIndex.lineBreakCountForRange(range.first,
                                                                 range.second);
    }
    const qint64 insertedLineBreaks = static_cast<qint64>(
        text.count(QLatin1Char('\n'))) * normalized.size();
    const qint64 insertedLength = static_cast<qint64>(text.length())
        * normalized.size();
    QString errorMessage;
    if (!validateMutation(removedLength,
                          insertedLength,
                          removedLineBreaks,
                          insertedLineBreaks,
                          insertedLength * sizeof(QChar),
                          text.isEmpty() ? 0 : normalized.size(),
                          &errorMessage)) {
        return rejectedMutation(errorMessage);
    }

    const bool wasDirty = isDirty();
    const int firstAffectedLine = m_lineIndex.lineFromOffset(normalized.first().first);
    const QPair<int, int>& lastRange = normalized.last();
    const int lastAffectedLine = m_lineIndex.lineFromOffset(lastRange.first + lastRange.second);
    bool removesLineBreak = false;
    for (const QPair<int, int>& range : normalized) {
        if (m_lineIndex.lineFromOffset(range.first + range.second)
            != m_lineIndex.lineFromOffset(range.first)) {
            removesLineBreak = true;
            break;
        }
    }
    const bool lineStructureChanged = text.contains(QLatin1Char('\n')) || removesLineBreak;
    const int oldLineCount = m_lineIndex.lineCount();
    for (int i = normalized.size() - 1; i >= 0; --i) {
        const int offset = normalized.at(i).first;
        const int length = normalized.at(i).second;
        m_pieceTable.replace(offset, length, text);
        m_lineIndex.replace(offset, length, text);
    }
    const int lineDelta = m_lineIndex.lineCount() - oldLineCount;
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
            0, std::min(ranges.at(i).second, m_pieceTable.length() - offset));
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
    qint64 removedLength = 0;
    qint64 insertedLength = 0;
    qint64 removedLineBreaks = 0;
    qint64 insertedLineBreaks = 0;
    qint64 insertedPieceCount = 0;
    qint64 insertedStorageBytes = 0;
    for (int i = 0; i < normalized.size(); ++i) {
        removedLength += normalized.at(i).second;
        insertedLength += insertedTexts.at(i).length();
        removedLineBreaks += m_lineIndex.lineBreakCountForRange(
            normalized.at(i).first, normalized.at(i).second);
        insertedLineBreaks += insertedTexts.at(i).lineBreakCount();
        insertedPieceCount += insertedTexts.at(i).spans.size();
        insertedStorageBytes += m_pieceTable.additionalStorageBytes(
            insertedTexts.at(i));
    }
    QString errorMessage;
    if (!validateMutation(removedLength,
                          insertedLength,
                          removedLineBreaks,
                          insertedLineBreaks,
                          insertedStorageBytes,
                          insertedPieceCount,
                          &errorMessage)) {
        return rejectedMutation(errorMessage);
    }

    const bool wasDirty = isDirty();
    const int firstAffectedLine = m_lineIndex.lineFromOffset(normalized.first().first);
    const QPair<int, int>& lastRange = normalized.last();
    const int lastAffectedLine = m_lineIndex.lineFromOffset(lastRange.first + lastRange.second);
    bool lineStructureChanged = false;
    for (int i = 0; i < normalized.size(); ++i) {
        const QPair<int, int>& range = normalized.at(i);
        if (sliceContainsNewline(insertedTexts.at(i))
            || m_lineIndex.lineFromOffset(range.first + range.second)
                != m_lineIndex.lineFromOffset(range.first)) {
            lineStructureChanged = true;
            break;
        }
    }
    const int oldLineCount = m_lineIndex.lineCount();
    for (int i = normalized.size() - 1; i >= 0; --i) {
        const int offset = normalized.at(i).first;
        const int length = normalized.at(i).second;
        m_pieceTable.replaceWithSlice(offset, length, insertedTexts.at(i));
        m_lineIndex.replace(offset, length, insertedTexts.at(i));
    }
    const int lineDelta = m_lineIndex.lineCount() - oldLineCount;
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

bool DocumentModel::storageCompactionRecommended() const
{
    return m_pieceTable.compactionRecommended();
}

quint64 DocumentModel::storageGeneration() const
{
    return m_pieceTable.storageGeneration();
}

PreparedStorageCompactionCandidate DocumentModel::selectStorageCompactionCandidate(
    int maximumLength) const
{
    PreparedStorageCompactionCandidate candidate =
        m_pieceTable.selectCompactionCandidate(maximumLength);
    candidate.expectedDocumentRevision = m_revision;
    return candidate;
}

bool DocumentModel::commitStorageCompactionCandidate(
    MaterializedStorageCompactionCandidate candidate)
{
    if (candidate.expectedDocumentRevision != m_revision
        || !m_pieceTable.commitCompactionCandidate(std::move(candidate))) {
        return false;
    }
    m_pieceTable.finishCompaction();
    emit storageCompacted();
    return true;
}

std::size_t DocumentModel::storedBufferBytes() const
{
    return m_pieceTable.storedBufferBytes();
}

std::size_t DocumentModel::estimatedMemoryBytes() const
{
    return sizeof(DocumentModel)
        + m_pieceTable.estimatedMemoryBytes()
        + m_lineIndex.estimatedMemoryBytes()
        + static_cast<std::size_t>(m_filePath.capacity()) * sizeof(QChar)
        + static_cast<std::size_t>(m_displayName.capacity()) * sizeof(QChar)
        + static_cast<std::size_t>(m_encoding.capacity()) * sizeof(QChar)
        + static_cast<std::size_t>(m_lineEnding.capacity()) * sizeof(QChar);
}

int DocumentModel::storedBufferCount() const
{
    return m_pieceTable.storedBufferCount();
}

int DocumentModel::pieceCount() const
{
    return m_pieceTable.pieceCount();
}

TextSnapshot DocumentModel::createSnapshot() const
{
    TextSnapshot snapshot;
    snapshot.filePath = m_filePath;
    m_pieceTable.forEachSpan([&snapshot](int offset, const QString& buffer, int start, int length) {
        TextSpan span;
        span.offset = offset;
        span.buffer = buffer;
        span.start = start;
        span.length = length;
        snapshot.spans.append(span);
    });
    snapshot.encoding = m_encoding;
    snapshot.lineEnding = m_lineEnding;
    snapshot.revision = m_revision;
    snapshot.contentStateId = m_contentStateId;
    return snapshot;
}

TextSnapshot DocumentModel::createSearchSnapshot() const
{
    TextSnapshot snapshot;
    snapshot.filePath = m_filePath;
    m_pieceTable.forEachSpan([&snapshot](int offset, const QString& buffer, int start, int length) {
        TextSpan span;
        span.offset = offset;
        span.buffer = buffer;
        span.start = start;
        span.length = length;
        snapshot.spans.append(span);
    });
    snapshot.encoding = m_encoding;
    snapshot.lineEnding = m_lineEnding;
    snapshot.revision = m_revision;
    snapshot.contentStateId = m_contentStateId;
    return snapshot;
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

void DocumentModel::rebuildLineIndex()
{
    m_lineIndex.reset();
    int offset = 0;
    m_pieceTable.forEachPiece(
        [this, &offset](const QString& buffer, int start, int length) {
            for (int i = 0; i < length; ++i) {
                if (buffer.at(start + i) == QLatin1Char('\n')) {
                    m_lineIndex.appendLineStart(offset + i + 1);
                }
            }
            offset += length;
        });
}

int DocumentModel::clampOffset(int offset) const
{
    return std::max(0, std::min(offset, m_pieceTable.length()));
}

bool DocumentModel::validateInitialDocument(const LoadedDocument& loaded,
                                            QString* errorMessage) const
{
    qint64 textBytes = EditorLimits::utf16Bytes(loaded.text.length());
    qint64 lineCount = 1;
    if (!loaded.chunks.isEmpty()) {
        textBytes = 0;
        for (const TextChunk& chunk : loaded.chunks) {
            textBytes += EditorLimits::utf16Bytes(chunk.text.length());
        }
    }
    if (!loaded.lineStarts.isEmpty()) {
        lineCount = loaded.lineStarts.size();
    } else {
        qint64 lineBreaks = loaded.text.count(QLatin1Char('\n'));
        for (const TextChunk& chunk : loaded.chunks) {
            lineBreaks += chunk.text.count(QLatin1Char('\n'));
        }
        lineCount += lineBreaks;
    }

    const qint64 pieceCount = loaded.chunks.isEmpty() ? 1 : loaded.chunks.size();
    const qint64 estimatedBytes = textBytes
        + lineCount * static_cast<qint64>(sizeof(int) * 2)
        + pieceCount * 256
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

bool DocumentModel::validateMutation(qint64 removedLength,
                                     qint64 insertedLength,
                                     qint64 removedLineBreaks,
                                     qint64 insertedLineBreaks,
                                     qint64 insertedStorageBytes,
                                     qint64 insertedPieceCount,
                                     QString* errorMessage) const
{
    const qint64 resultingLength = static_cast<qint64>(length())
        - removedLength + insertedLength;
    const qint64 resultingLineCount = static_cast<qint64>(lineCount())
        - removedLineBreaks + insertedLineBreaks;
    if (resultingLength > std::numeric_limits<int>::max()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("操作被拒绝：文档长度超过内部位置上限。");
        }
        return false;
    }
    if (resultingLineCount > EditorLimits::MaximumLineCount) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("操作被拒绝：文档不能超过500万行。");
        }
        return false;
    }
    if (insertedLength == 0) {
        return true;
    }

    const qint64 lineIndexGrowth = std::max<qint64>(0, insertedLineBreaks)
        * static_cast<qint64>(sizeof(int) * 2);
    const qint64 pieceGrowth = std::max<qint64>(0, insertedPieceCount) * 256;
    const qint64 estimatedPeak = static_cast<qint64>(estimatedMemoryBytes())
        + std::max<qint64>(0, insertedStorageBytes)
        + lineIndexGrowth
        + pieceGrowth;
    if (estimatedPeak > EditorLimits::MaximumDocumentMemoryBytes) {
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
