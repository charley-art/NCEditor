#include "session/EditorSession.h"

#include "clipboard/EditorClipboard.h"
#include "commands/EditCommand.h"
#include "cursor/EditorCursor.h"
#include "decorations/TextDecorationStore.h"
#include "document/DocumentModel.h"
#include "editing/EditorLimits.h"
#include "layout/EditorViewLayout.h"
#include "presentation/EditorLineWindowModel.h"
#include "search/CurrentFindSession.h"
#include "search/SearchEngine.h"

#include <QTimer>

#include <algorithm>
#include <cmath>
#include <utility>

class EditorSession::SessionFindTarget final
    : public FindTarget {
public:
    explicit SessionFindTarget(EditorSession& session)
        : m_session(session)
    {
        connect(
            m_session.m_document.get(),
            &DocumentModel::changed,
            this,
            [this](const DocumentChange& change) {
                invalidateVisibleDecorations();
                emit documentChanged(
                    change,
                    m_session.m_document->revision());
            });
    }

    TextSnapshot createFindSnapshot() const override
    {
        return m_session.m_document->createSearchSnapshot();
    }

    int findRevision() const override
    {
        return m_session.m_document->revision();
    }

    int findAnchorOffset() const override
    {
        return m_session.m_cursor->position();
    }

    bool isFindAvailable() const override
    {
        return !m_session.m_shuttingDown;
    }

    void updateFindPresentation(
        const QString& query,
        int revision,
        const SearchMatch& currentMatch,
        bool hasCurrentMatch) override
    {
        const bool unchanged =
            m_query == query
            && m_revision == revision
            && m_hasCurrentMatch == hasCurrentMatch
            && (!hasCurrentMatch
                || (m_currentMatch.offset
                        == currentMatch.offset
                    && m_currentMatch.length
                        == currentMatch.length));
        if (unchanged) {
            return;
        }
        m_query = query;
        m_revision = revision;
        m_currentMatch = currentMatch;
        m_hasCurrentMatch = hasCurrentMatch;
        invalidateVisibleDecorations();
        emit m_session.frameInvalidated();
    }

    bool activateFindMatch(
        const SearchMatch& match,
        int expectedRevision) override
    {
        if (expectedRevision
                != m_session.m_document->revision()
            || match.length <= 0
            || match.offset < 0
            || match.offset + match.length
                > m_session.m_document->length()) {
            return false;
        }
        m_currentMatch = match;
        m_hasCurrentMatch = true;
        m_revision = expectedRevision;
        m_session.m_cursor->selectRange(
            match.offset,
            match.offset + match.length);
        m_session.m_viewLayout->updateVisibleRange();
        invalidateVisibleDecorations();
        emit m_session.frameInvalidated();
        return true;
    }

    void clearFindPresentation() override
    {
        m_query.clear();
        m_revision = -1;
        m_currentMatch = SearchMatch();
        m_hasCurrentMatch = false;
        invalidateVisibleDecorations();
        emit m_session.frameInvalidated();
    }

    bool replaceFindMatch(
        const SearchMatch& match,
        int expectedRevision,
        const QString& replacement) override
    {
        if (expectedRevision
                != m_session.m_document->revision()
            || match.length <= 0
            || match.offset < 0
            || match.offset + match.length
                > m_session.m_document->length()) {
            return false;
        }
        const int revisionBefore =
            m_session.m_document->revision();
        m_session.replaceRange(
            match.offset,
            match.length,
            replacement);
        return m_session.m_document->revision()
            != revisionBefore;
    }

    bool replaceAllFindMatches(
        const QVector<SearchMatch>& matches,
        int expectedRevision,
        const QString& replacement) override
    {
        if (expectedRevision
                != m_session.m_document->revision()
            || matches.isEmpty()) {
            return false;
        }
        QVector<QPair<int, int>> ranges;
        ranges.reserve(matches.size());
        for (const SearchMatch& match : matches) {
            if (match.length <= 0
                || match.offset < 0
                || match.offset + match.length
                    > m_session.m_document->length()) {
                return false;
            }
            ranges.append(
                qMakePair(match.offset, match.length));
        }
        const int revisionBefore =
            m_session.m_document->revision();
        m_session.replaceRanges(ranges, replacement);
        return m_session.m_document->revision()
            != revisionBefore;
    }

    void prepareVisibleDecorations(
        int visibleStart,
        int visibleEnd,
        int documentRevision)
    {
        if (m_query.isEmpty()
            || m_revision != documentRevision
            || visibleEnd <= visibleStart) {
            invalidateVisibleDecorations();
            return;
        }

        const int margin =
            std::max(0, m_query.length() - 1);
        if (m_visibleQuery == m_query
            && m_visibleRevision
                == documentRevision
            && m_visibleStart == visibleStart
            && m_visibleEnd == visibleEnd) {
            return;
        }

        const TextSnapshot snapshot =
            m_session.m_document->createSearchSnapshot();
        QVector<TextDecoration> decorations;
        const int searchStart =
            std::max(0, visibleStart - margin);
        const int searchEnd = std::min(
            m_session.m_document->length(),
            visibleEnd + margin);
        const QVector<SearchMatch> matches =
            SearchEngine::findInRange(
                snapshot,
                m_query,
                searchStart,
                searchEnd,
                4096);
        for (const SearchMatch& match : matches) {
            if (match.offset + match.length
                    <= visibleStart
                || match.offset >= visibleEnd) {
                continue;
            }
            TextDecoration decoration;
            decoration.offset = match.offset;
            decoration.length = match.length;
            decoration.kind =
                m_hasCurrentMatch
                    && m_currentMatch.offset
                        == match.offset
                    && m_currentMatch.length
                        == match.length
                ? DecorationKind::CurrentSearchMatch
                : DecorationKind::SearchMatch;
            decorations.append(decoration);
        }
        m_session.m_decorationStore->replace(
            DecorationSource::Search,
            documentRevision,
            decorations);
        m_visibleQuery = m_query;
        m_visibleRevision = documentRevision;
        m_visibleStart = visibleStart;
        m_visibleEnd = visibleEnd;
    }

private:
    void invalidateVisibleDecorations()
    {
        m_visibleQuery.clear();
        m_visibleRevision = -1;
        m_visibleStart = -1;
        m_visibleEnd = -1;
        m_session.m_decorationStore->clear(
            DecorationSource::Search);
    }

private:
    EditorSession& m_session;
    QString m_query;
    QString m_visibleQuery;
    SearchMatch m_currentMatch;
    int m_revision = -1;
    int m_visibleRevision = -1;
    int m_visibleStart = -1;
    int m_visibleEnd = -1;
    bool m_hasCurrentMatch = false;
};

EditorSession::EditorSession(EditorClipboard& clipboard,
                             QObject* parent)
    : EditorSession(parent, &clipboard)
{
}

EditorSession::EditorSession(QObject* parent,
                             EditorClipboard* clipboard)
    : QObject(parent)
    , m_document(new DocumentModel)
    , m_cursor(new EditorCursor(*m_document))
    , m_viewLayout(new EditorViewLayout(*m_document))
    , m_decorationStore(new TextDecorationStore)
    , m_lineModel(new EditorLineWindowModel(
          *m_document,
          *m_cursor,
          *m_viewLayout,
          *m_decorationStore,
          this))
    , m_findTarget(new SessionFindTarget(*this))
    , m_clipboard(clipboard)
{
    qRegisterMetaType<EditorErrorCode>("EditorErrorCode");
    connect(m_document.get(), &DocumentModel::dirtyChanged,
            this, &EditorSession::dirtyChanged);

    connect(m_cursor.get(), &EditorCursor::positionChanged,
            this, &EditorSession::cursorChanged);
    connect(m_cursor.get(), &EditorCursor::selectionChanged,
            this, &EditorSession::selectionChanged);
    connect(m_cursor.get(), &EditorCursor::changed, this, [this]() {
        ensureCursorVisible();
        emit activeLineChanged();
        emit frameInvalidated();
    });
    connect(this, &EditorSession::cursorChanged,
            this, &EditorSession::scrollSummaryChanged);
    connect(this, &EditorSession::scrollChanged,
            this, &EditorSession::scrollSummaryChanged);
    connect(this, &EditorSession::frameInvalidated,
            this, &EditorSession::scheduleLinePresentationRefresh);
}

EditorSession::~EditorSession()
{
    shutdown();
}

void EditorSession::shutdown()
{
    if (m_shuttingDown) {
        return;
    }
    m_shuttingDown = true;
    m_findTarget->clearFindPresentation();
}

bool EditorSession::initialize(LoadedDocument loaded)
{
    const EditorErrorCode error =
        m_document->initialize(std::move(loaded));
    if (error != EditorErrorCode::None) {
        emit errorOccurred(error);
        return false;
    }
    m_cursor->setPosition(0);
    m_viewLayout->reset();
    emit scrollChanged();
    emit activeLineChanged();
    emit frameInvalidated();
    return true;
}

QString EditorSession::fileName() const { return m_document->fileName(); }
QString EditorSession::filePath() const { return m_document->filePath(); }
bool EditorSession::isDirty() const { return m_document->isDirty(); }

void EditorSession::setFilePath(const QString& filePath)
{
    if (m_document->filePath() == filePath) {
        return;
    }
    m_document->setFilePath(filePath);
    emit filePathChanged();
}

TextSnapshot EditorSession::createSaveSnapshot() const
{
    return m_document->createSnapshot();
}

void EditorSession::markSaved(int savedRevision, int savedContentStateId)
{
    m_document->markSaved(savedRevision, savedContentStateId);
}

const DocumentModel* EditorSession::document() const { return m_document.get(); }
EditorCursor* EditorSession::cursor() { return m_cursor.get(); }
const EditorCursor* EditorSession::cursor() const { return m_cursor.get(); }
QObject* EditorSession::lineModel() const { return m_lineModel.get(); }
int EditorSession::cursorLine() const { return m_cursor->line(); }
int EditorSession::cursorColumn() const { return m_cursor->column(); }
#ifdef QT_TESTLIB_LIB
TextDecorationStore* EditorSession::decorationStore()
{
    return m_decorationStore.get();
}
FindTarget* EditorSession::findTargetForTests() const
{
    return m_findTarget.get();
}
DocumentModel* EditorSession::mutableDocumentForTests() { return m_document.get(); }
EditorViewLayout* EditorSession::viewLayoutForTests()
{
    return m_viewLayout.get();
}
EditorLineWindowModel* EditorSession::lineWindowModelForTests()
{
    return m_lineModel.get();
}
bool EditorSession::canUndo() const { return m_document->canUndo(); }
bool EditorSession::canRedo() const { return m_document->canRedo(); }
#endif

void EditorSession::setViewportSize(const QSizeF& size)
{
    if (m_viewLayout->setViewportSize(size, m_cursor->position())) {
        ensureCursorVisible();
        notifyViewportChanged();
    }
}

void EditorSession::updateVisibleRange()
{
    m_viewLayout->updateVisibleRange();
}

void EditorSession::insertText(const QString& text)
{
    if (!m_enabled || text.isEmpty()) {
        return;
    }
    const QString normalized = normalizeLineEndings(text);
    const SelectionRange selection = m_cursor->snapshot().selection;
    const int offset = selection.start();
    const int removedLength = selection.end() - selection.start();
    if (!EditorLimits::interactiveOperationFits(
            removedLength, normalized.length())) {
        emit errorOccurred(EditorErrorCode::OperationTooLarge);
        return;
    }

    SelectionRange after;
    after.anchor = offset + normalized.length();
    after.head = after.anchor;
    EditCommand::MergeKind mergeKind = EditCommand::MergeKind::None;
    if (removedLength == 0
        && normalized.length() == 1
        && normalized.at(0) != QLatin1Char('\n')
        && normalized.at(0) != QLatin1Char('\t')) {
        mergeKind = EditCommand::MergeKind::Typing;
    }
    applyCommand(EditCommand::replace(
        *m_document,
        offset,
        removedLength,
        normalized,
        selection,
        after,
        mergeKind));
}

void EditorSession::deleteBackward()
{
    if (!m_enabled) {
        return;
    }
    const SelectionRange selection = m_cursor->snapshot().selection;
    int offset = selection.start();
    int removedLength = selection.end() - selection.start();
    EditCommand::MergeKind mergeKind = EditCommand::MergeKind::None;
    if (removedLength == 0) {
        if (selection.cursorOffset() <= 0) {
            return;
        }
        offset = selection.cursorOffset() - 1;
        removedLength = 1;
        mergeKind = EditCommand::MergeKind::Backspace;
    }
    SelectionRange after;
    after.anchor = offset;
    after.head = offset;
    if (!EditorLimits::interactiveOperationFits(removedLength, 0)) {
        emit errorOccurred(EditorErrorCode::OperationTooLarge);
        return;
    }
    applyCommand(EditCommand::replace(
        *m_document,
        offset,
        removedLength,
        QString(),
        selection,
        after,
        mergeKind));
}

void EditorSession::deleteForward()
{
    if (!m_enabled) {
        return;
    }
    const SelectionRange selection = m_cursor->snapshot().selection;
    int offset = selection.start();
    int removedLength = selection.end() - selection.start();
    EditCommand::MergeKind mergeKind = EditCommand::MergeKind::None;
    if (removedLength == 0) {
        if (selection.cursorOffset() >= m_document->length()) {
            return;
        }
        offset = selection.cursorOffset();
        removedLength = 1;
        mergeKind = EditCommand::MergeKind::DeleteForward;
    }
    SelectionRange after;
    after.anchor = offset;
    after.head = offset;
    if (!EditorLimits::interactiveOperationFits(removedLength, 0)) {
        emit errorOccurred(EditorErrorCode::OperationTooLarge);
        return;
    }
    applyCommand(EditCommand::replace(
        *m_document,
        offset,
        removedLength,
        QString(),
        selection,
        after,
        mergeKind));
}

void EditorSession::replaceRange(int offset, int length, const QString& text)
{
    if (!m_enabled) {
        return;
    }
    offset = std::max(0, std::min(offset, m_document->length()));
    length = std::max(0, std::min(length, m_document->length() - offset));
    const QString normalized = normalizeLineEndings(text);
    if (!EditorLimits::interactiveOperationFits(
            length, normalized.length())) {
        emit errorOccurred(EditorErrorCode::OperationTooLarge);
        return;
    }
    const SelectionRange before = m_cursor->snapshot().selection;
    SelectionRange after;
    after.anchor = offset + normalized.length();
    after.head = after.anchor;
    applyCommand(EditCommand::replace(
        *m_document,
        offset,
        length,
        normalized,
        before,
        after));
}

void EditorSession::replaceRanges(const QVector<QPair<int, int>>& ranges,
                                  const QString& text)
{
    if (!m_enabled || ranges.isEmpty()) {
        return;
    }
    QVector<QPair<int, int>> clampedRanges;
    clampedRanges.reserve(ranges.size());
    for (const QPair<int, int>& range : ranges) {
        const int offset = std::max(0, std::min(range.first, m_document->length()));
        const int length = std::max(0, std::min(range.second,
                                                m_document->length() - offset));
        if (length > 0) {
            clampedRanges.append(qMakePair(offset, length));
        }
    }
    if (clampedRanges.isEmpty()) {
        return;
    }
    const QString normalized = normalizeLineEndings(text);
    qint64 removedQChars = 0;
    for (const QPair<int, int>& range : clampedRanges) {
        removedQChars += range.second;
    }
    const qint64 insertedQChars =
        static_cast<qint64>(normalized.length()) * clampedRanges.size();
    if (!EditorLimits::interactiveOperationFits(
            removedQChars, insertedQChars)) {
        emit errorOccurred(EditorErrorCode::OperationTooLarge);
        return;
    }
    const SelectionRange before = m_cursor->snapshot().selection;
    SelectionRange after;
    after.anchor = clampedRanges.first().first + normalized.length();
    after.head = after.anchor;
    applyCommand(EditCommand::replaceAll(
        *m_document,
        clampedRanges,
        normalized,
        before,
        after));
}

void EditorSession::scrollBy(qreal dx, qreal dy)
{
    if (!m_enabled) {
        return;
    }
    if (m_viewLayout->scrollBy(dx, dy, m_cursor->position())) {
        notifyViewportChanged();
    }
}

void EditorSession::setScroll(qreal x, qreal y)
{
    if (!m_enabled) {
        return;
    }
    if (m_viewLayout->setScroll(x, y, m_cursor->position())) {
        notifyViewportChanged();
    }
}

bool EditorSession::multiSelectMode() const { return m_multiSelectMode; }

void EditorSession::setMultiSelectMode(bool enabled)
{
    if (!m_enabled && enabled) {
        return;
    }
    if (m_multiSelectMode == enabled) {
        return;
    }
    m_multiSelectMode = enabled;
    if (!enabled) {
        m_cursor->clearSelection();
    }
    emit multiSelectModeChanged();
}

bool EditorSession::hasSelection() const { return m_cursor->hasSelection(); }
bool EditorSession::isEnabled() const { return m_enabled; }

void EditorSession::setEnabled(bool enabled)
{
    if (m_enabled == enabled) {
        return;
    }
    m_enabled = enabled;
    emit interactionEnabledChanged();
}

qreal EditorSession::verticalScrollPosition() const
{
    return m_viewLayout->verticalPosition();
}

void EditorSession::setVerticalScrollPosition(qreal position)
{
    if (!m_enabled) {
        return;
    }
    if (m_viewLayout->setVerticalPosition(position, m_cursor->position())) {
        notifyViewportChanged();
    }
}

qreal EditorSession::verticalScrollSize() const
{
    return m_viewLayout->verticalSize();
}

qreal EditorSession::horizontalScrollPosition() const
{
    return m_viewLayout->horizontalPosition(m_cursor->position());
}

void EditorSession::setHorizontalScrollPosition(qreal position)
{
    if (!m_enabled) {
        return;
    }
    if (m_viewLayout->setHorizontalPosition(position, m_cursor->position())) {
        notifyViewportChanged();
    }
}

qreal EditorSession::horizontalScrollSize() const
{
    return m_viewLayout->horizontalSize(m_cursor->position());
}

QString EditorSession::scrollSummary() const
{
    if (m_document->lineCount() <= 0) {
        return QStringLiteral("0/0 (0%)");
    }
    const int currentLine = m_document->lineFromOffset(m_cursor->position()) + 1;
    const int percent = std::max(1, static_cast<int>(
        std::round(verticalScrollPosition() * 100.0)));
    return QStringLiteral("%1/%2 (%3%)")
        .arg(currentLine)
        .arg(m_document->lineCount())
        .arg(percent);
}

QString EditorSession::activeLineText() const
{
    return m_document->lineText(m_cursor->line());
}

int EditorSession::activeLineStartOffset() const
{
    return m_document->lineStartOffset(m_cursor->line());
}

int EditorSession::activeLineSelectionStart() const
{
    const int lineStart = activeLineStartOffset();
    const int lineEnd = m_document->lineEndOffset(m_cursor->line());
    return std::max(
        0,
        std::min(lineEnd, m_cursor->selectionStart()) - lineStart);
}

int EditorSession::activeLineSelectionEnd() const
{
    const int lineStart = activeLineStartOffset();
    const int lineEnd = m_document->lineEndOffset(m_cursor->line());
    return std::max(
        0,
        std::min(lineEnd, m_cursor->selectionEnd()) - lineStart);
}

qreal EditorSession::lineHeight() const
{
    return m_viewLayout->lineHeight();
}

qreal EditorSession::horizontalScrollPixels() const
{
    return m_viewLayout->scrollX();
}

void EditorSession::setViewportGeometry(qreal width, qreal height)
{
    setViewportSize(QSizeF(
        std::max<qreal>(0.0, width),
        std::max<qreal>(0.0, height)));
}

void EditorSession::scrollByPixels(qreal dx, qreal dy)
{
    scrollBy(dx, dy);
}

void EditorSession::setCursorAtLineColumn(
    int line,
    int column,
    bool extend)
{
    if (!m_enabled || m_document->lineCount() <= 0) {
        return;
    }
    line = std::max(
        0,
        std::min(line, m_document->lineCount() - 1));
    int target =
        m_document->offsetFromLineColumn(line, column);
    SelectionMode mode = SelectionMode::Move;
    if (extend && m_multiSelectMode) {
        const int anchor = m_cursor->anchor();
        const int maximum =
            EditorLimits::maximumSelectionQChars();
        target = std::max(
            anchor - maximum,
            std::min(anchor + maximum, target));
        mode = SelectionMode::Extend;
    }
    m_cursor->setPosition(target, mode);
}

bool EditorSession::applyActiveLineEdit(
    const QString& previousText,
    const QString& nextText,
    int cursorColumn)
{
    if (!m_enabled
        || m_multiSelectMode
        || nextText.contains(QLatin1Char('\n'))
        || nextText.contains(QLatin1Char('\r'))
        || previousText != activeLineText()) {
        return false;
    }
    if (previousText == nextText) {
        setCursorAtLineColumn(
            m_cursor->line(), cursorColumn, false);
        return true;
    }

    int prefix = 0;
    const int commonLength = std::min(
        previousText.length(), nextText.length());
    while (prefix < commonLength
           && previousText.at(prefix)
               == nextText.at(prefix)) {
        ++prefix;
    }
    int suffix = 0;
    while (suffix < commonLength - prefix
           && previousText.at(
                  previousText.length() - suffix - 1)
               == nextText.at(
                  nextText.length() - suffix - 1)) {
        ++suffix;
    }

    const int line = m_cursor->line();
    const int offset =
        activeLineStartOffset() + prefix;
    const int removedLength =
        previousText.length() - prefix - suffix;
    const QString insertedText =
        nextText.mid(
            prefix,
            nextText.length() - prefix - suffix);
    const int revisionBefore = m_document->revision();
    replaceRange(
        offset,
        removedLength,
        insertedText);
    if (m_document->revision() == revisionBefore) {
        return false;
    }
    setCursorAtLineColumn(line, cursorColumn, false);
    return true;
}

void EditorSession::moveCursorLeft()
{
    if (m_enabled) {
        m_cursor->moveLeft();
    }
}

void EditorSession::moveCursorRight()
{
    if (m_enabled) {
        m_cursor->moveRight();
    }
}

void EditorSession::moveCursorUp()
{
    if (m_enabled) {
        m_cursor->moveUp();
    }
}

void EditorSession::moveCursorDown()
{
    if (m_enabled) {
        m_cursor->moveDown();
    }
}

void EditorSession::moveCursorToLineStart()
{
    if (m_enabled) {
        m_cursor->moveToLineStart();
    }
}

void EditorSession::moveCursorToLineEnd()
{
    if (m_enabled) {
        m_cursor->moveToLineEnd();
    }
}

void EditorSession::moveCursorPageUp()
{
    if (!m_enabled) {
        return;
    }
    const int lines = std::max(
        1,
        static_cast<int>(
            m_viewLayout->viewportSize().height()
            / m_viewLayout->lineHeight()));
    m_cursor->moveByLines(
        -lines, SelectionMode::Move);
}

void EditorSession::moveCursorPageDown()
{
    if (!m_enabled) {
        return;
    }
    const int lines = std::max(
        1,
        static_cast<int>(
            m_viewLayout->viewportSize().height()
            / m_viewLayout->lineHeight()));
    m_cursor->moveByLines(
        lines, SelectionMode::Move);
}

void EditorSession::insertLineBreak()
{
    insertText(QStringLiteral("\n"));
}

void EditorSession::copySelection()
{
    if (!m_enabled) {
        return;
    }
    copySelectionToEditorClipboard();
}

void EditorSession::cutSelection()
{
    if (!m_enabled) {
        return;
    }
    if (copySelectionToEditorClipboard()) {
        deleteSelection();
    }
}

void EditorSession::paste()
{
    if (!m_enabled || !m_clipboard || m_clipboard->isEmpty()) {
        return;
    }
    const QString& text = m_clipboard->text();
    if (!EditorLimits::interactiveOperationFits(
            m_cursor->selectionEnd() - m_cursor->selectionStart(),
            text.length())) {
        emit errorOccurred(EditorErrorCode::OperationTooLarge);
        return;
    }
    insertText(text);
}

void EditorSession::deleteSelection()
{
    if (m_enabled && hasSelection()) {
        deleteForward();
    }
}

void EditorSession::undo()
{
    if (m_enabled && m_document->canUndo()) {
        applyHistory(EditDirection::Undo);
    }
}

void EditorSession::redo()
{
    if (m_enabled && m_document->canRedo()) {
        applyHistory(EditDirection::Redo);
    }
}

void EditorSession::clearSelection()
{
    if (m_enabled) {
        m_cursor->clearSelection();
    }
}

void EditorSession::applyCommand(EditCommand command)
{
    if (command.isEmpty() || m_shuttingDown || !m_enabled) {
        return;
    }
    if (command.operationQChars()
        > EditorLimits::MaximumInteractiveQChars) {
        emit errorOccurred(EditorErrorCode::OperationTooLarge);
        return;
    }
    EditResult result =
        m_document->execute(std::move(command));
    finishEdit(result);
}

void EditorSession::applyHistory(EditDirection direction)
{
    if (!m_enabled) {
        return;
    }
    EditResult result =
        direction == EditDirection::Redo
        ? m_document->redo()
        : m_document->undo();
    finishEdit(result);
}

void EditorSession::finishEdit(const EditResult& result)
{
    if (result.error != EditorErrorCode::None) {
        emit errorOccurred(result.error);
    }
    if (!result.applied) {
        return;
    }
    m_viewLayout->invalidate(result.change);
    m_cursor->notifyDocumentChanged();
    m_cursor->setSelection(result.selection);
    m_decorationStore->clear(DecorationSource::Syntax);
    m_viewLayout->updateVisibleRange();
    emit historyChanged();
    emit scrollChanged();
    emit activeLineChanged();
    emit frameInvalidated();
}

bool EditorSession::copySelectionToEditorClipboard()
{
    if (!m_enabled || !m_clipboard || !hasSelection()) {
        return false;
    }
    const qint64 characters = m_cursor->selectionEnd() - m_cursor->selectionStart();
    if (characters > EditorLimits::MaximumClipboardQChars) {
        emit errorOccurred(EditorErrorCode::OperationTooLarge);
        return false;
    }
    if (m_clipboard->setText(m_document->text(
            m_cursor->selectionStart(),
            static_cast<int>(characters)))) {
        return true;
    }
    emit errorOccurred(EditorErrorCode::ClipboardWriteFailed);
    return false;
}

void EditorSession::ensureCursorVisible()
{
    if (m_viewLayout->ensureOffsetVisible(m_cursor->position())) {
        notifyViewportChanged();
    }
}

void EditorSession::notifyViewportChanged()
{
    emit scrollChanged();
    emit frameInvalidated();
}

void EditorSession::scheduleLinePresentationRefresh()
{
    if (m_lineRefreshPending) {
        return;
    }
    m_lineRefreshPending = true;
    QTimer::singleShot(
        0,
        this,
        [this]() {
            refreshLinePresentation();
        });
}

void EditorSession::refreshLinePresentation()
{
    m_lineRefreshPending = false;
    const int firstLine = std::max(
        0,
        std::min(
            m_document->lineCount() - 1,
            m_viewLayout->firstVisibleLine()));
    const int lastLine = std::min(
        m_document->lineCount() - 1,
        m_viewLayout->lastVisibleLine());
    const int visibleStart =
        m_document->lineStartOffset(firstLine);
    const int visibleEnd =
        m_document->lineEndOffset(lastLine);
    m_findTarget->prepareVisibleDecorations(
        visibleStart,
        visibleEnd,
        m_document->revision());
    m_lineModel->refresh();
}

QString EditorSession::normalizeLineEndings(const QString& text)
{
    if (!text.contains(QLatin1Char('\r'))) {
        return text;
    }
    QString normalized = text;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    return normalized;
}

FindTarget* EditorSession::findTarget() const
{
    return m_findTarget.get();
}
