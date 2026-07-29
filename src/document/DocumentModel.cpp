#include "document/DocumentModel.h"

#include "commands/EditCommand.h"
#include "commands/UndoManager.h"
#include "editing/EditorLimits.h"

#include <QFileInfo>

#include <algorithm>
#include <limits>
#include <utility>

DocumentModel::DocumentModel(QObject* parent)
    : QObject(parent)
    , m_undoManager(new UndoManager)
{
}

DocumentModel::~DocumentModel() = default;

EditorErrorCode DocumentModel::initialize(LoadedDocument loaded)
{
    const EditorErrorCode validation =
        validateInitialDocument(loaded);
    if (validation != EditorErrorCode::None) {
        return validation;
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
    m_undoManager->clear();
    if (m_text.nodeCount() > EditorLimits::MaximumRopeNodeCount) {
        m_text = PersistentRope();
        return EditorErrorCode::StorageTooFragmented;
    }
    emit dirtyChanged();
    return EditorErrorCode::None;
}

EditResult DocumentModel::execute(EditCommand command)
{
    return m_undoManager->execute(std::move(command), *this);
}

EditResult DocumentModel::undo()
{
    return m_undoManager->undo(*this);
}

EditResult DocumentModel::redo()
{
    return m_undoManager->redo(*this);
}

bool DocumentModel::canUndo() const
{
    return m_undoManager->canUndo();
}

bool DocumentModel::canRedo() const
{
    return m_undoManager->canRedo();
}

void DocumentModel::clearHistory()
{
    m_undoManager->clear();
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
                                 EditorErrorCode* error)
{
    if (error) {
        *error = EditorErrorCode::None;
    }
    if (command.m_changes.isEmpty()) {
        if (error) {
            *error = EditorErrorCode::EmptyEdit;
        }
        return false;
    }
    if (command.operationQChars()
        > EditorLimits::MaximumInteractiveQChars) {
        if (error) {
            *error = EditorErrorCode::OperationTooLarge;
        }
        return false;
    }

    int firstOffset = m_text.length();
    int lastEnd = 0;
    int previousEnd = -1;
    int removedLength = 0;
    int insertedLength = 0;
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
            if (error) {
                *error = EditorErrorCode::DocumentMismatch;
            }
            return false;
        }
        previousEnd = position + expected.length();
        firstOffset = std::min(firstOffset, position);
        lastEnd = std::max(lastEnd, previousEnd);
        removedLength += expected.length();
        insertedLength += replacement.length();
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

    const EditorErrorCode validation =
        validateCandidate(candidate, command, direction);
    if (validation != EditorErrorCode::None) {
        if (error) {
            *error = validation;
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

EditorErrorCode DocumentModel::validateInitialDocument(
    const LoadedDocument& loaded) const
{
    qint64 textLength = 0;
    qint64 lineBreaks = 0;
    int currentLineLength = 0;
    for (const QString& chunk : loaded.chunks) {
        textLength += chunk.length();
        for (const QChar ch : chunk) {
            if (ch == QLatin1Char('\n')) {
                ++lineBreaks;
                currentLineLength = 0;
                continue;
            }
            ++currentLineLength;
            if (currentLineLength > EditorLimits::MaximumLineQChars) {
                return EditorErrorCode::LineTooLong;
            }
        }
    }
    if (textLength > std::numeric_limits<int>::max()) {
        return EditorErrorCode::PositionLimitExceeded;
    }
    if (lineBreaks + 1 > EditorLimits::MaximumLineCount) {
        return EditorErrorCode::LineLimitExceeded;
    }
    if (textLength > EditorLimits::MaximumDocumentQChars) {
        return EditorErrorCode::DocumentTooLarge;
    }
    return EditorErrorCode::None;
}

EditorErrorCode DocumentModel::validateCandidate(
    const PersistentRope& candidate,
    const EditCommand& command,
    EditDirection direction) const
{
    if (candidate.lineCount() > EditorLimits::MaximumLineCount) {
        return EditorErrorCode::LineLimitExceeded;
    }
    if (candidate.length() > EditorLimits::MaximumDocumentQChars) {
        return EditorErrorCode::DocumentTooLarge;
    }
    if (candidate.nodeCount() > EditorLimits::MaximumRopeNodeCount) {
        return EditorErrorCode::StorageTooFragmented;
    }
    for (const EditCommand::TextChange& item : command.m_changes) {
        const int position = direction == EditDirection::Redo
            ? item.newPosition
            : item.oldPosition;
        const QString& replacement = direction == EditDirection::Redo
            ? item.newText
            : item.oldText;
        const int startLine = candidate.lineFromOffset(position);
        const int replacementEnd = std::min(
            candidate.length(), position + replacement.length());
        const int endLine = candidate.lineFromOffset(replacementEnd);
        for (int line = startLine; line <= endLine; ++line) {
            if (candidate.lineEndOffset(line)
                    - candidate.lineStartOffset(line)
                > EditorLimits::MaximumLineQChars) {
                return EditorErrorCode::LineTooLong;
            }
        }
    }
    return EditorErrorCode::None;
}

void DocumentModel::advanceContentState()
{
    m_contentStateId = m_nextContentStateId++;
}
