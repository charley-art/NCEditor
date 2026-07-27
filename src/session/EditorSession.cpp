#include "session/EditorSession.h"

#include "async/AsyncTaskService.h"
#include "clipboard/EditorClipboard.h"
#include "commands/EditCommand.h"
#include "commands/UndoManager.h"
#include "cursor/EditorCursor.h"
#include "decorations/TextDecorationStore.h"
#include "document/DocumentModel.h"
#include "editing/EditorLimits.h"
#include "layout/EditorViewLayout.h"
#include "parsing/ParserService.h"
#include "rendering/RenderFrame.h"
#include "search/SearchEngine.h"
#include "search/SearchState.h"
#include "tasks/WorkspaceTaskGate.h"

#include <QThread>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

EditorSession::EditorSession(AsyncTaskService& async,
                             WorkspaceTaskGate& taskGate,
                             EditorClipboard& clipboard,
                             QObject* parent)
    : EditorSession(&async, &taskGate, &clipboard, parent)
{
}

#ifdef QT_TESTLIB_LIB
EditorSession::EditorSession(AsyncTaskService* async,
                             QObject* parent,
                             WorkspaceTaskGate* taskGate,
                             EditorClipboard* clipboard)
    : EditorSession(async, taskGate, clipboard, parent)
{
}
#endif

EditorSession::EditorSession(AsyncTaskService* async,
                             WorkspaceTaskGate* taskGate,
                             EditorClipboard* clipboard,
                             QObject* parent)
    : QObject(parent)
    , m_document(new DocumentModel)
    , m_cursor(new EditorCursor(*m_document))
    , m_viewConfig(new EditorViewConfig)
    , m_viewLayout(new EditorViewLayout(
          *m_document, m_viewConfig->layout))
    , m_undoManager(new UndoManager)
    , m_parserService(new ParserService)
    , m_decorationStore(new TextDecorationStore)
    , m_searchState(new SearchState)
    , m_async(async)
    , m_taskGate(taskGate)
    , m_clipboard(clipboard)
{
    connect(m_document.get(), &DocumentModel::dirtyChanged,
            this, &EditorSession::dirtyChanged);

    connect(m_cursor.get(), &EditorCursor::positionChanged,
            this, &EditorSession::cursorChanged);
    connect(m_cursor.get(), &EditorCursor::selectionChanged,
            this, &EditorSession::selectionChanged);
    connect(m_cursor.get(), &EditorCursor::changed, this, [this]() {
        ensureCursorVisible();
        emit repaintRequested();
    });
    m_searchRefreshTimer.setSingleShot(true);
    m_searchRefreshTimer.setInterval(180);
    connect(&m_searchRefreshTimer, &QTimer::timeout, this, [this]() {
        startSearch(m_searchState->query(),
                    m_refreshPreferredOffset,
                    m_refreshSelectMatch);
    });
    connect(this, &EditorSession::cursorChanged,
            this, &EditorSession::scrollSummaryChanged);
    connect(this, &EditorSession::scrollChanged,
            this, &EditorSession::scrollSummaryChanged);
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
    m_searchRefreshTimer.stop();
    m_pendingSearch.valid = false;
    cancelSearchTask();
}

bool EditorSession::initialize(LoadedDocument loaded)
{
    QString errorMessage;
    if (!m_document->initialize(std::move(loaded), &errorMessage)) {
        emit errorOccurred(errorMessage);
        return false;
    }
    m_cursor->setPosition(0);
    m_preeditText.clear();
    m_preeditCursor = 0;
    m_viewLayout->reset();
    emit scrollChanged();
    emit repaintRequested();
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
#ifdef QT_TESTLIB_LIB
TextDecorationStore* EditorSession::decorationStore()
{
    return m_decorationStore.get();
}
SearchState* EditorSession::searchState() { return m_searchState.get(); }
DocumentModel* EditorSession::mutableDocumentForTests() { return m_document.get(); }
EditorViewLayout* EditorSession::viewLayoutForTests()
{
    return m_viewLayout.get();
}
bool EditorSession::canUndo() const { return m_undoManager->canUndo(); }
bool EditorSession::canRedo() const { return m_undoManager->canRedo(); }
#endif

RenderFrame EditorSession::buildRenderFrame(
    const QRectF& exposedRect,
    qreal devicePixelRatio)
{
    if (QThread::currentThread() != thread()) {
        if (!m_renderThreadViolationReported.exchange(
                true, std::memory_order_relaxed)) {
            QMetaObject::invokeMethod(
                this,
                [this]() {
                    emit errorOccurred(QStringLiteral(
                        "Render frame request was rejected because it "
                        "arrived on the wrong thread."));
                },
                Qt::QueuedConnection);
        }
        RenderFrame fallback;
        fallback.exposedRect = exposedRect;
        fallback.textClipRect = exposedRect;
        fallback.devicePixelRatio =
            devicePixelRatio > 0.0 ? devicePixelRatio : 1.0;
        return fallback;
    }
    const EditorLayoutSnapshot layout =
        m_viewLayout->prepareLayout(
            m_preeditText,
            m_preeditCursor);
    prepareVisibleHighlights(layout);

    EditorViewState state;
    state.cursorOffset = m_cursor->position();
    state.selection = m_cursor->selection();
    state.decorations =
        m_decorationStore->decorationsInRange(
            DecorationSource::Syntax,
            layout.visibleStartOffset,
            layout.visibleEndOffset,
            layout.documentRevision);
    state.decorations +=
        m_decorationStore->decorationsInRange(
            DecorationSource::Search,
            layout.visibleStartOffset,
            layout.visibleEndOffset,
            layout.documentRevision);

    return composeRenderFrame(
        layout,
        state,
        *m_viewConfig,
        exposedRect,
        devicePixelRatio);
}

QRectF EditorSession::inputMethodCursorRect() const
{
    return m_viewLayout->prepareLayout(
        m_preeditText,
        m_preeditCursor).preeditCursorRect(
            m_cursor->position());
}

QFont EditorSession::editorFont() const
{
    return m_viewLayout->editorFont();
}

int EditorSession::positionAt(const QPointF& point) const
{
    return m_viewLayout->prepareLayout().offsetAtViewPoint(point);
}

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

void EditorSession::prepareVisibleHighlights()
{
    prepareVisibleHighlights(m_viewLayout->prepareLayout(
        m_preeditText, m_preeditCursor));
}

void EditorSession::prepareVisibleHighlights(
    const EditorLayoutSnapshot& layout)
{
    QVector<TextDecoration> syntaxDecorations;
    for (const PreparedLine& line : layout.lines) {
        if (line.visibleText.isEmpty()) {
            continue;
        }
        const int textOffset =
            line.lineStartOffset + line.firstColumn;
        syntaxDecorations += m_parserService->parseVisibleText(
            textOffset,
            line.visibleText);
    }
    m_decorationStore->replace(
        DecorationSource::Syntax,
        layout.documentRevision,
        syntaxDecorations);
    prepareVisibleSearchDecorations(layout);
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
        emit errorOccurred(QStringLiteral(
            "Operation exceeds the 524,288 character limit."));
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
        emit errorOccurred(QStringLiteral(
            "Operation exceeds the 524,288 character limit."));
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
        emit errorOccurred(QStringLiteral(
            "Operation exceeds the 524,288 character limit."));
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
        emit errorOccurred(QStringLiteral(
            "Operation exceeds the 524,288 character limit."));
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
        emit errorOccurred(QStringLiteral(
            "Operation exceeds the 524,288 character limit."));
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

void EditorSession::moveCursorPageUp(bool select)
{
    Q_UNUSED(select);
    const int lines = std::max(1, static_cast<int>(
        m_viewLayout->viewportSize().height() / m_viewLayout->lineHeight()));
    m_cursor->moveByLines(-lines, SelectionMode::Move);
}

void EditorSession::moveCursorPageDown(bool select)
{
    Q_UNUSED(select);
    const int lines = std::max(1, static_cast<int>(
        m_viewLayout->viewportSize().height() / m_viewLayout->lineHeight()));
    m_cursor->moveByLines(lines, SelectionMode::Move);
}

void EditorSession::setCursorFromPoint(const QPointF& point, bool select)
{
    if (!m_enabled) {
        return;
    }
    Q_UNUSED(select);
    m_cursor->setPosition(positionAt(point),
                          SelectionMode::Move);
}

bool EditorSession::updateSelectionFromPoint(const QPointF& point)
{
    if (!m_enabled || !m_multiSelectMode) {
        return false;
    }
    const int anchor = m_cursor->anchor();
    const int requested = positionAt(point);
    const int maximumSelection = EditorLimits::maximumSelectionQChars();
    const int target = std::max(anchor - maximumSelection,
                                std::min(anchor + maximumSelection,
                                         requested));
    m_cursor->setPosition(target, SelectionMode::Extend);
    if (target != requested) {
        return false;
    }
    constexpr qreal Margin = 28.0;
    qreal dx = 0.0;
    qreal dy = 0.0;
    const QSizeF viewport = m_viewLayout->viewportSize();
    if (point.x() < Margin) {
        dx = -24.0;
    } else if (point.x() > viewport.width() - Margin) {
        dx = 24.0;
    }
    if (point.y() < Margin) {
        dy = -24.0;
    } else if (point.y() > viewport.height() - Margin) {
        dy = 24.0;
    }
    if (dx != 0.0 || dy != 0.0) {
        scrollBy(dx, dy);
    }
    return true;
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

void EditorSession::setPreeditText(const QString& text, int cursorPosition)
{
    if (!m_enabled && !text.isEmpty()) {
        return;
    }
    m_preeditText = text;
    m_preeditCursor = std::max(0, std::min(cursorPosition, text.length()));
    emit repaintRequested();
}

void EditorSession::commitInputMethodText(const QString& text,
                                          int replacementStart,
                                          int replacementLength)
{
    const SelectionRange before = m_cursor->snapshot().selection;
    int offset = before.start();
    int removedLength = before.end() - before.start();
    if (replacementStart != 0 || replacementLength > 0 || before.isEmpty()) {
        const qint64 requestedOffset = static_cast<qint64>(before.cursorOffset())
            + replacementStart;
        offset = static_cast<int>(std::max<qint64>(
            0, std::min<qint64>(requestedOffset, m_document->length())));
        removedLength = std::max(0, std::min(replacementLength,
                                             m_document->length() - offset));
    }
    setPreeditText(QString(), 0);
    if (!text.isEmpty() || removedLength > 0) {
        replaceRange(offset, removedLength, text);
    }
}

QString EditorSession::preeditText() const { return m_preeditText; }
int EditorSession::preeditCursor() const { return m_preeditCursor; }

bool EditorSession::multiSelectMode() const { return m_multiSelectMode; }

void EditorSession::setMultiSelectMode(bool enabled)
{
    if (!m_enabled) {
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
    if (!enabled) {
        setPreeditText(QString(), 0);
    }
    emit interactionEnabledChanged();
}
bool EditorSession::isLoading() const { return m_searchState->isSearching(); }
int EditorSession::searchResultCount() const
{
    return m_searchState->totalMatchCount();
}
int EditorSession::currentSearchIndex() const
{
    return m_searchState->currentOrdinal();
}

QString EditorSession::searchSummary() const
{
    if (m_searchState->queryTooLong()) {
        return QStringLiteral("查询过长（上限 %1 个字符）")
            .arg(EditorLimits::MaximumSearchQueryLength);
    }
    if (m_searchState->totalMatchCount() <= 0) {
        return m_searchState->isSearching() ? QStringLiteral("搜索中...")
                                            : QStringLiteral("0/0");
    }
    const QString total =
        QString::number(m_searchState->totalMatchCount());
    const QString current =
        QString::number(std::max(
            0, m_searchState->currentOrdinal() + 1));
    return QStringLiteral("%1/%2")
        .arg(current)
        .arg(total);
}

int EditorSession::maximumSearchQueryLength() const
{
    return EditorLimits::MaximumSearchQueryLength;
}

bool EditorSession::replaceAllAllowed() const
{
    const int count = m_searchState->totalMatchCount();
    return !m_searchState->isSearching()
        && count > 0
        && count <= MaxReplaceAllMatches
        && m_searchState->hasCompleteMatchSet()
        && m_searchState->revision() == m_document->revision();
}

int EditorSession::replaceAllLimit() const { return MaxReplaceAllMatches; }

QString EditorSession::replaceAllStatus() const
{
    const int count = m_searchState->totalMatchCount();
    if (m_searchState->isSearching()) {
        return QStringLiteral("正在查找，请稍候。");
    }
    if (count <= 0) {
        return {};
    }
    if (count > MaxReplaceAllMatches
        || !m_searchState->hasCompleteMatchSet()) {
        return QStringLiteral("匹配数量超过上限 %1，请使用单个替换。")
            .arg(MaxReplaceAllMatches);
    }
    return QStringLiteral("可全部替换 %1 处匹配。").arg(count);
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
        emit errorOccurred(
            QStringLiteral("Operation exceeds the 524,288 character limit."));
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
    if (m_enabled && m_undoManager->canUndo()) {
        applyHistory(EditDirection::Undo);
    }
}

void EditorSession::redo()
{
    if (m_enabled && m_undoManager->canRedo()) {
        applyHistory(EditDirection::Redo);
    }
}

void EditorSession::clearSelection()
{
    if (m_enabled) {
        m_cursor->clearSelection();
    }
}

void EditorSession::findText(const QString& query)
{
    if (m_enabled || m_searchTaskRunning) {
        startSearch(query, m_cursor->position(), true);
    }
}

void EditorSession::endSearch()
{
    m_searchRefreshTimer.stop();
    m_pendingSearch.valid = false;
    cancelSearchTask();
    ++m_nextSearchRequestId;
    m_searchState->clearSearch();
    invalidateVisibleSearchDecorations();
    if (!m_searchTaskRunning) {
        m_searchTaskToken.reset();
    }
    emit loadingChanged();
    emit searchChanged();
    emit repaintRequested();
}

void EditorSession::findNext()
{
    if (!m_enabled) {
        return;
    }
    if (m_searchState->isSearching()) {
        return;
    }
    if (m_searchState->nextInWindow(true)) {
        selectSearchMatch();
        emit searchChanged();
        emit repaintRequested();
        return;
    }
    if (m_searchState->totalMatchCount() > 0) {
        startDirectionalSearch(SearchDirection::Forward);
    }
}

void EditorSession::findPrevious()
{
    if (!m_enabled) {
        return;
    }
    if (m_searchState->isSearching()) {
        return;
    }
    if (m_searchState->previousInWindow(true)) {
        selectSearchMatch();
        emit searchChanged();
        emit repaintRequested();
        return;
    }
    if (m_searchState->totalMatchCount() > 0) {
        startDirectionalSearch(SearchDirection::Backward);
    }
}

void EditorSession::replaceCurrent(const QString& query,
                                   const QString& replacement)
{
    if (!m_enabled || query.isEmpty()) {
        return;
    }
    if (m_searchState->query() != query) {
        findText(query);
        return;
    }
    if (m_searchState->isSearching() || !m_searchState->hasCurrentMatch()) {
        return;
    }
    const SearchMatch match = m_searchState->currentMatch();
    const TextSnapshot snapshot = m_document->createSearchSnapshot();
    if (snapshot.revision != m_searchState->revision()
        || !SearchEngine::matchesAt(snapshot, query, match.offset)) {
        m_searchState->invalidateResults(m_document->revision());
        invalidateVisibleSearchDecorations();
        emit searchChanged();
        emit repaintRequested();
        return;
    }
    const int nextSearchOffset = match.offset + replacement.length();
    const int revisionBefore = m_document->revision();
    replaceRange(match.offset, match.length, replacement);
    if (m_document->revision() == revisionBefore) {
        return;
    }
    scheduleSearchRefresh(nextSearchOffset, true);
}

void EditorSession::replaceAll(const QString& query,
                               const QString& replacement)
{
    if (!m_enabled || query.isEmpty()) {
        return;
    }
    if (m_searchState->query() != query) {
        findText(query);
        return;
    }
    if (m_searchState->isSearching()) {
        return;
    }
    if (!replaceAllAllowed()) {
        emit errorOccurred(QStringLiteral(
            "Replace all requires a complete, current search result."));
        emit searchChanged();
        emit repaintRequested();
        return;
    }
    QVector<QPair<int, int>> ranges;
    ranges.reserve(m_searchState->matches().size());
    for (const SearchMatch& match : m_searchState->matches()) {
        ranges.append(qMakePair(match.offset, match.length));
    }
    replaceRanges(ranges, replacement);
    scheduleSearchRefresh(m_cursor->position(), false);
}

void EditorSession::applyCommand(EditCommand command)
{
    if (command.isEmpty() || m_shuttingDown || !m_enabled) {
        return;
    }
    if (command.operationQChars()
        > EditorLimits::MaximumInteractiveQChars) {
        emit errorOccurred(
            QStringLiteral("Operation exceeds the 524,288 character limit."));
        return;
    }
    EditResult result = m_undoManager->execute(
        std::move(command), *m_document);
    finishEdit(result);
}

void EditorSession::applyHistory(EditDirection direction)
{
    const bool redo = direction == EditDirection::Redo;
    const qint64 operationQChars = redo
        ? m_undoManager->nextRedoOperationQChars()
        : m_undoManager->nextUndoOperationQChars();
    if (!m_enabled
        || operationQChars > EditorLimits::MaximumInteractiveQChars) {
        if (m_enabled) {
            emit errorOccurred(QStringLiteral(
                "History operation exceeds the 524,288 character limit."));
        }
        return;
    }
    EditResult result = redo ? m_undoManager->redo(*m_document)
                             : m_undoManager->undo(*m_document);
    finishEdit(result);
}

void EditorSession::finishEdit(const EditResult& result)
{
    if (!result.errorMessage.isEmpty()) {
        emit errorOccurred(result.errorMessage);
    }
    if (!result.applied) {
        return;
    }
    m_viewLayout->invalidate(result.change);
    m_cursor->notifyDocumentChanged();
    m_cursor->setSelection(result.selection);
    m_decorationStore->clear(DecorationSource::Syntax);
    m_pendingSearch.valid = false;
    cancelSearchTask();
    ++m_nextSearchRequestId;
    m_searchState->invalidateResults(m_document->revision());
    invalidateVisibleSearchDecorations();
    if (!m_searchState->query().isEmpty() && !m_searchState->queryTooLong()) {
        scheduleSearchRefresh(m_cursor->position(), false);
    }
    m_viewLayout->updateVisibleRange();
    emit historyChanged();
    emit loadingChanged();
    emit searchChanged();
    emit scrollChanged();
    emit repaintRequested();
}

bool EditorSession::copySelectionToEditorClipboard()
{
    if (!m_enabled || !m_clipboard || !hasSelection()) {
        return false;
    }
    const qint64 characters = m_cursor->selectionEnd() - m_cursor->selectionStart();
    if (characters > EditorLimits::MaximumClipboardQChars) {
        emit errorOccurred(
            QStringLiteral("Copy exceeds the 524,288 character limit."));
        return false;
    }
    if (m_clipboard->setText(m_document->text(
            m_cursor->selectionStart(),
            static_cast<int>(characters)))) {
        return true;
    }
    emit errorOccurred(QStringLiteral("Unable to copy the selected text."));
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
    emit repaintRequested();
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

void EditorSession::startSearch(const QString& query,
                                int preferredOffset,
                                bool selectMatch)
{
    m_searchRefreshTimer.stop();
    const int requestId = ++m_nextSearchRequestId;
    const bool queryTooLong = query.length() > EditorLimits::MaximumSearchQueryLength;
    m_searchState->setQueryTooLong(queryTooLong);
    m_searchState->begin(query, requestId, m_document->revision());
    invalidateVisibleSearchDecorations();

    if (query.isEmpty() || queryTooLong) {
        m_pendingSearch.valid = false;
        cancelSearchTask();
        emit loadingChanged();
        emit searchChanged();
        emit repaintRequested();
        return;
    }

    if (m_searchTaskRunning) {
        cancelSearchTask();
        m_pendingSearch.query = query;
        m_pendingSearch.requestId = requestId;
        m_pendingSearch.revision = m_document->revision();
        m_pendingSearch.operation = SearchOperation::Collect;
        m_pendingSearch.anchorOffset = 0;
        m_pendingSearch.preferredOffset = preferredOffset;
        m_pendingSearch.selectMatch = selectMatch;
        m_pendingSearch.valid = true;
        emit loadingChanged();
        emit searchChanged();
        emit repaintRequested();
        return;
    }

    launchSearch(query,
                 requestId,
                 m_document->revision(),
                 SearchOperation::Collect,
                 0,
                 preferredOffset,
                 selectMatch);
}

void EditorSession::startDirectionalSearch(SearchDirection direction)
{
    if (m_searchState->query().isEmpty()
        || m_searchState->queryTooLong()) {
        return;
    }

    const int requestId = ++m_nextSearchRequestId;
    m_searchState->beginNavigation(requestId);
    const SearchOperation operation =
        direction == SearchDirection::Forward
            ? SearchOperation::WindowForward
            : SearchOperation::WindowBackward;
    const SearchMatch current = m_searchState->currentMatch();
    const int anchorOffset = m_searchState->hasCurrentMatch()
        ? (direction == SearchDirection::Forward
               ? current.offset + std::max(1, current.length)
               : current.offset)
        : m_cursor->position();

    if (m_searchTaskRunning) {
        cancelSearchTask();
        m_pendingSearch.query = m_searchState->query();
        m_pendingSearch.requestId = requestId;
        m_pendingSearch.revision = m_document->revision();
        m_pendingSearch.operation = operation;
        m_pendingSearch.anchorOffset = anchorOffset;
        m_pendingSearch.preferredOffset = anchorOffset;
        m_pendingSearch.selectMatch = true;
        m_pendingSearch.valid = true;
        return;
    }

    launchSearch(m_searchState->query(),
                 requestId,
                 m_document->revision(),
                 operation,
                 anchorOffset,
                 anchorOffset,
                 true);
}

void EditorSession::launchSearch(const QString& query,
                                 int requestId,
                                 int revision,
                                 SearchOperation operation,
                                 int anchorOffset,
                                 int preferredOffset,
                                 bool selectMatch)
{
    if (m_shuttingDown || revision != m_document->revision()
        || requestId != m_searchState->requestId()) {
        return;
    }

    if (!m_searchTaskToken && m_taskGate) {
        HeavyTaskToken token = m_taskGate->tryAcquire(this, HeavyTaskType::Search);
        if (!token.isValid()) {
            m_searchState->invalidateResults(m_document->revision());
            emit errorOccurred(QStringLiteral("Another time-consuming task is running."));
            emit loadingChanged();
            emit searchChanged();
            return;
        }
        m_searchTaskToken = std::make_shared<HeavyTaskToken>(std::move(token));
    }

    SearchRequest request;
    request.snapshot = m_document->createSearchSnapshot();
    request.query = query;
    request.requestId = requestId;
    request.maximumStoredMatches = MaxReplaceAllMatches;
    request.preferredOffset = preferredOffset;
    request.startOffset = 0;
    request.endOffset = -1;
    m_searchTaskRunning = true;
    m_runningSearchOperation = operation;
    m_runningSearchSourceOrdinal =
        m_searchState->currentOrdinal();
    m_runningSearchSelectMatch = selectMatch;
    m_searchCancelFlag = std::make_shared<std::atomic_bool>(false);
    const auto cancelFlag = m_searchCancelFlag;
    const auto taskRetention = m_searchTaskToken;
    if (!m_async) {
        SearchResult result;
        if (operation == SearchOperation::Collect) {
            result = SearchEngine::findAll(request, cancelFlag);
        } else {
            const SearchDirection direction =
                operation == SearchOperation::WindowForward
                    ? SearchDirection::Forward
                    : SearchDirection::Backward;
            result = SearchEngine::findWindow(
                request, direction, anchorOffset, true, cancelFlag);
        }
        handleSearchResult(result);
        return;
    }
    m_searchTaskId = m_async->submit<SearchResult>(
        QStringLiteral("search"),
        [request, operation, anchorOffset, cancelFlag, taskRetention]() {
            Q_UNUSED(taskRetention);
            if (operation == SearchOperation::Collect) {
                return SearchEngine::findAll(request, cancelFlag);
            }
            const SearchDirection direction =
                operation == SearchOperation::WindowForward
                    ? SearchDirection::Forward
                    : SearchDirection::Backward;
            return SearchEngine::findWindow(
                request, direction, anchorOffset, true, cancelFlag);
        },
        this,
        [this, taskRetention](const SearchResult& result) {
            Q_UNUSED(taskRetention);
            handleSearchResult(result);
        });
    if (m_searchTaskId < 0) {
        m_searchTaskRunning = false;
        m_searchCancelFlag.reset();
        m_searchTaskToken.reset();
        m_searchState->invalidateResults(m_document->revision());
        emit errorOccurred(QStringLiteral("无法开始搜索：后台任务服务已停止。"));
    }
    emit loadingChanged();
    emit searchChanged();
    emit repaintRequested();
}

void EditorSession::handleSearchResult(const SearchResult& result)
{
    const SearchOperation completedOperation = m_runningSearchOperation;
    const int sourceOrdinal = m_runningSearchSourceOrdinal;
    const bool selectMatch = m_runningSearchSelectMatch;
    m_searchTaskRunning = false;
    m_searchTaskId = -1;
    m_searchCancelFlag.reset();
    if (m_pendingSearch.valid) {
        const PendingSearch pending = m_pendingSearch;
        m_pendingSearch.valid = false;
        launchSearch(pending.query,
                     pending.requestId,
                     pending.revision,
                     pending.operation,
                     pending.anchorOffset,
                     pending.preferredOffset,
                     pending.selectMatch);
        return;
    }

    bool applied = false;
    if (result.revision == m_document->revision()) {
        if (completedOperation == SearchOperation::Collect) {
            applied = m_searchState->applyResult(result);
        } else if (m_searchState->accepts(result)) {
            if (!result.matches.isEmpty()) {
                const bool forward =
                    completedOperation
                    == SearchOperation::WindowForward;
                const int firstOrdinal = result.wrapped
                    ? (forward
                           ? 0
                           : m_searchState->totalMatchCount()
                               - result.matches.size())
                    : (forward
                           ? sourceOrdinal + 1
                           : sourceOrdinal
                               - result.matches.size());
                m_searchState->replaceWindow(
                    result.matches,
                    firstOrdinal);
                m_searchState->setCurrentCachedIndex(
                    forward
                        ? 0
                        : result.matches.size() - 1);
                applied = true;
            }
        }
    }
    if (applied && selectMatch) {
        selectSearchMatch();
    }
    invalidateVisibleSearchDecorations();
    if (m_searchTaskToken) {
        m_searchTaskToken->release();
    }
    m_searchTaskToken.reset();
    emit loadingChanged();
    emit searchChanged();
    emit repaintRequested();
}

void EditorSession::cancelSearchTask()
{
    if (m_searchCancelFlag) {
        m_searchCancelFlag->store(true, std::memory_order_relaxed);
    }
}

void EditorSession::scheduleSearchRefresh(
    int preferredOffset,
    bool selectMatch)
{
    m_refreshPreferredOffset = std::max(
        0, std::min(preferredOffset, m_document->length()));
    m_refreshSelectMatch = selectMatch;
    m_searchRefreshTimer.start();
}

void EditorSession::invalidateVisibleSearchDecorations()
{
    m_visibleSearchQuery.clear();
    m_visibleSearchRevision = -1;
    m_visibleSearchStart = -1;
    m_visibleSearchEnd = -1;
    m_decorationStore->clear(DecorationSource::Search);
}

void EditorSession::prepareVisibleSearchDecorations(
    const EditorLayoutSnapshot& layout)
{
    const QString query = m_searchState->query();
    if (query.isEmpty() || m_searchState->queryTooLong()
        || layout.lines.isEmpty()) {
        invalidateVisibleSearchDecorations();
        return;
    }

    const int margin = std::max(0, query.length() - 1);
    const int visibleStart = layout.visibleStartOffset;
    const int visibleEnd = layout.visibleEndOffset;
    if (m_visibleSearchQuery == query
        && m_visibleSearchRevision == layout.documentRevision
        && m_visibleSearchStart == visibleStart
        && m_visibleSearchEnd == visibleEnd) {
        return;
    }

    const TextSnapshot snapshot = m_document->createSearchSnapshot();
    QVector<TextDecoration> decorations;
    const SearchMatch current = m_searchState->currentMatch();
    int lastDecorationOffset = -1;
    int lastDecorationLength = -1;
    for (const PreparedLine& line : layout.lines) {
        const int sliceStart =
            line.lineStartOffset + line.firstColumn;
        const int sliceEnd =
            sliceStart + line.visibleText.length();
        if (sliceEnd <= sliceStart) {
            continue;
        }
        const int searchStart =
            std::max(0, sliceStart - margin);
        const int searchEnd = std::min(
            m_document->length(), sliceEnd + margin);
        const QVector<SearchMatch> matches =
            SearchEngine::findInRange(
                snapshot,
                query,
                searchStart,
                searchEnd,
                4096);
        for (const SearchMatch& match : matches) {
            if (match.offset + match.length <= sliceStart
                || match.offset >= sliceEnd
                || (match.offset == lastDecorationOffset
                    && match.length == lastDecorationLength)) {
                continue;
            }
            TextDecoration decoration;
            decoration.offset = match.offset;
            decoration.length = match.length;
            decoration.kind = m_searchState->hasCurrentMatch()
                    && current.offset == match.offset
                    && current.length == match.length
                ? DecorationKind::CurrentSearchMatch
                : DecorationKind::SearchMatch;
            decorations.append(decoration);
            lastDecorationOffset = match.offset;
            lastDecorationLength = match.length;
        }
    }
    m_decorationStore->replace(
        DecorationSource::Search,
        layout.documentRevision,
        decorations);
    m_visibleSearchQuery = query;
    m_visibleSearchRevision = layout.documentRevision;
    m_visibleSearchStart = visibleStart;
    m_visibleSearchEnd = visibleEnd;
}

void EditorSession::selectSearchMatch()
{
    if (!m_searchState->hasCurrentMatch()) {
        return;
    }
    const SearchMatch match = m_searchState->currentMatch();
    m_cursor->selectRange(match.offset, match.offset + match.length);
    m_viewLayout->updateVisibleRange();
    invalidateVisibleSearchDecorations();
}
