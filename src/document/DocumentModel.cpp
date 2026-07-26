#include "document/DocumentModel.h"

#include "commands/EditCommand.h"
#include "editing/EditorLimits.h"

#include <QFileInfo>

#include <algorithm>
#include <limits>
#include <utility>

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

    m_text = PersistentRope::fromChunks(std::move(loaded.chunks));
    m_revision = 0;
    m_savedRevision = 0;
    m_contentStateId = 0;
    m_savedContentStateId = 0;
    m_nextContentStateId = 1;
    if (m_text.nodeCount() > EditorLimits::MaximumRopeNodeCount) {
        m_text = PersistentRope();
        if (errorMessage) {
            *errorMessage = QStringLiteral(
                "Unable to open file: document storage is too fragmented.");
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

#ifdef QT_TESTLIB_LIB
QString DocumentModel::allText() const
{
    return m_text.allText();
}
#endif

QString DocumentModel::text(int offset, int length) const
{
    offset = clampOffset(offset);
    length = std::max(0, std::min(length, m_text.length() - offset));
    return m_text.text(offset, length);
}

QString DocumentModel::lineText(int line) const
{
    const int start = lineStartOffset(line);
    return m_text.text(start, lineEndOffset(line) - start);
}

QString DocumentModel::lineTextRange(int line,
                                     int firstColumn,
                                     int maxLength) const
{
    const int start = lineStartOffset(line);
    const int length = lineEndOffset(line) - start;
    firstColumn = std::max(0, std::min(firstColumn, length));
    maxLength = std::max(
        0, std::min(maxLength, length - firstColumn));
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

void DocumentModel::forEachChunk(
    const std::function<void(int offset, const QString& text)>& visitor) const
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

bool DocumentModel::applyCommand(const EditCommand& command,
                                 EditDirection direction,
                                 int targetContentStateId,
                                 DocumentChange* change,
                                 QString* errorMessage)
{
    if (command.m_changes.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral(
                "There is no text change to apply.");
        }
        return false;
    }
    if (command.operationQChars()
        > EditorLimits::MaximumInteractiveQChars) {
        if (errorMessage) {
            *errorMessage = QStringLiteral(
                "Operation exceeds the 524,288 character limit.");
        }
        return false;
    }

    int firstOffset = m_text.length();
    int lastEnd = 0;
    int previousEnd = -1;
    int removedLength = 0;
    int insertedLength = 0;
    bool deletionOnly = true;
    bool lineStructureChanged = false;
    for (const EditCommand::TextChange& item : command.m_changes) {
        const int position = direction == EditDirection::Redo
            ? item.oldPosition : item.newPosition;
        const QString& expected = direction == EditDirection::Redo
            ? item.oldText : item.newText;
        const QString& replacement = direction == EditDirection::Redo
            ? item.newText : item.oldText;
        if (position < 0
            || position > m_text.length()
            || expected.length() > m_text.length() - position
            || position < previousEnd
            || m_text.text(position, expected.length()) != expected) {
            if (errorMessage) {
                *errorMessage = QStringLiteral(
                    "The document no longer matches the edit command.");
            }
            return false;
        }
        previousEnd = position + expected.length();
        firstOffset = std::min(firstOffset, position);
        lastEnd = std::max(lastEnd, previousEnd);
        removedLength += expected.length();
        insertedLength += replacement.length();
        deletionOnly = deletionOnly && replacement.isEmpty();
        lineStructureChanged =
            lineStructureChanged
            || expected.contains(QLatin1Char('\n'))
            || replacement.contains(QLatin1Char('\n'));
    }

    PersistentRope candidate = m_text;
    for (int i = command.m_changes.size() - 1; i >= 0; --i) {
        const EditCommand::TextChange& item = command.m_changes.at(i);
        const int position = direction == EditDirection::Redo
            ? item.oldPosition : item.newPosition;
        const QString& expected = direction == EditDirection::Redo
            ? item.oldText : item.newText;
        const QString& replacement = direction == EditDirection::Redo
            ? item.newText : item.oldText;
        candidate = candidate.replaced(
            position, expected.length(), replacement);
    }

    QString validationError;
    if (!validateCandidate(candidate, deletionOnly, &validationError)) {
        if (errorMessage) {
            *errorMessage = validationError;
        }
        return false;
    }

    DocumentChange appliedChange;
    appliedChange.offset = firstOffset;
    appliedChange.removedLength = removedLength;
    appliedChange.insertedLength = insertedLength;
    appliedChange.firstAffectedLine =
        m_text.lineFromOffset(firstOffset);
    appliedChange.lastAffectedLine =
        m_text.lineFromOffset(lastEnd);
    appliedChange.lineStructureChanged = lineStructureChanged;

    const bool wasDirty = isDirty();
    const int oldLineCount = m_text.lineCount();
    m_text = std::move(candidate);
    appliedChange.lineDelta = m_text.lineCount() - oldLineCount;
    ++m_revision;
    if (targetContentStateId >= 0) {
        m_contentStateId = targetContentStateId;
        m_nextContentStateId = std::max(
            m_nextContentStateId, targetContentStateId + 1);
    } else {
        advanceContentState();
    }

    if (change) {
        *change = appliedChange;
    }
    emit changed(appliedChange);
    if (wasDirty != isDirty()) {
        emit dirtyChanged();
    }
    return true;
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

void DocumentModel::markSaved(int savedRevision,
                              int savedContentStateId)
{
    if (savedRevision < m_savedRevision
        || savedRevision > m_revision
        || savedContentStateId < 0) {
        return;
    }
    const bool wasDirty = isDirty();
    m_savedRevision = savedRevision;
    m_savedContentStateId = savedContentStateId;
    if (wasDirty != isDirty()) {
        emit dirtyChanged();
    }
}

int DocumentModel::clampOffset(int offset) const
{
    return std::max(0, std::min(offset, m_text.length()));
}

bool DocumentModel::validateInitialDocument(
    const LoadedDocument& loaded,
    QString* errorMessage) const
{
    qint64 textLength = 0;
    qint64 lineBreaks = 0;
    for (const QString& chunk : loaded.chunks) {
        textLength += chunk.length();
        lineBreaks += chunk.count(QLatin1Char('\n'));
    }
    if (textLength > std::numeric_limits<int>::max()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral(
                "Unable to open file: document position exceeds the internal limit.");
        }
        return false;
    }
    if (lineBreaks + 1 > EditorLimits::MaximumLineCount) {
        if (errorMessage) {
            *errorMessage = QStringLiteral(
                "Unable to open file: line count exceeds 5,000,000.");
        }
        return false;
    }
    if (textLength > EditorLimits::MaximumDocumentQChars) {
        if (errorMessage) {
            *errorMessage = QStringLiteral(
                "Unable to open file: decoded document exceeds 48 Mi QChars.");
        }
        return false;
    }
    return true;
}

bool DocumentModel::validateCandidate(
    const PersistentRope& candidate,
    bool deletionOnly,
    QString* errorMessage) const
{
    if (deletionOnly) {
        return true;
    }
    if (candidate.lineCount() > EditorLimits::MaximumLineCount) {
        if (errorMessage) {
            *errorMessage = QStringLiteral(
                "Operation rejected: document cannot exceed 5,000,000 lines.");
        }
        return false;
    }
    if (candidate.length() > EditorLimits::MaximumDocumentQChars) {
        if (errorMessage) {
            *errorMessage = QStringLiteral(
                "Operation rejected: document cannot exceed 48 Mi QChars.");
        }
        return false;
    }
    if (candidate.nodeCount() > EditorLimits::MaximumRopeNodeCount) {
        if (errorMessage) {
            *errorMessage = QStringLiteral(
                "Operation rejected: document storage is too fragmented.");
        }
        return false;
    }
    return true;
}

void DocumentModel::advanceContentState()
{
    m_contentStateId = m_nextContentStateId++;
}
