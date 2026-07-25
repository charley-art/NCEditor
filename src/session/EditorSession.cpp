#include "session/EditorSession.h"

#include "async/AsyncTaskService.h"
#include "clipboard/TextSliceMimeData.h"
#include "commands/EditCommand.h"
#include "commands/MultiReplaceCommand.h"
#include "commands/ReplaceCommand.h"
#include "commands/UndoManager.h"
#include "cursor/EditorCursor.h"
#include "document/DocumentModel.h"
#include "editing/EditorLimits.h"
#include "layout/EditorViewLayout.h"
#include "parsing/HighlightStore.h"
#include "parsing/ParserService.h"
#include "rendering/RenderContext.h"
#include "rendering/Renderer.h"
#include "search/SearchEngine.h"
#include "search/SearchState.h"
#include "tasks/WorkspaceTaskGate.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QFontMetricsF>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

qint64 nativeClipboardUnicodeBytes()
{
#ifdef Q_OS_WIN
    if (!OpenClipboard(nullptr)) {
        return -1;
    }
    HANDLE handle = GetClipboardData(CF_UNICODETEXT);
    const qint64 bytes = handle
        ? static_cast<qint64>(GlobalSize(handle))
        : 0;
    CloseClipboard();
    return bytes;
#else
    return -1;
#endif
}

}

EditorSession::EditorSession(AsyncTaskService* async,
                             QObject* parent,
                             WorkspaceTaskGate* taskGate)
    : QObject(parent)
    , m_document(new DocumentModel)
    , m_cursor(new EditorCursor(*m_document))
    , m_viewLayout(new EditorViewLayout(*m_document))
    , m_renderer(new Renderer)
    , m_undoManager(new UndoManager)
    , m_parserService(new ParserService)
    , m_highlightStore(new HighlightStore)
    , m_searchState(new SearchState)
    , m_async(async)
    , m_taskGate(taskGate)
{
    m_parserService->attach(m_document.get());
    m_parserService->attachStore(m_highlightStore.get());

    m_storageCompactionTimer.setSingleShot(true);
    m_storageCompactionTimer.setInterval(200);
    connect(&m_storageCompactionTimer, &QTimer::timeout,
            this, &EditorSession::startStorageCompaction);

    connect(m_document.get(), &DocumentModel::dirtyChanged,
            this, &EditorSession::dirtyChanged);
    connect(m_document.get(), &DocumentModel::storageCompacted, this, [this]() {
        m_cachedSearchSnapshot = TextSnapshot();
        m_cachedSearchSnapshotRevision = -1;
    });

    connect(m_cursor.get(), &EditorCursor::positionChanged,
            this, &EditorSession::cursorChanged);
    connect(m_cursor.get(), &EditorCursor::selectionChanged,
            this, &EditorSession::selectionChanged);
    connect(m_cursor.get(), &EditorCursor::changed, this, [this]() {
        ensureCursorVisible();
        emit repaintRequested();
    });
    connect(m_parserService.get(), &ParserService::highlightChanged,
            this, &EditorSession::repaintRequested);

    m_searchRefreshTimer.setSingleShot(true);
    m_searchRefreshTimer.setInterval(180);
    connect(&m_searchRefreshTimer, &QTimer::timeout, this, [this]() {
        startSearch(m_searchState->query());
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
    m_storageCompactionTimer.stop();
    cancelStorageCompaction();
    m_storageCompactionTaskToken.reset();
}

bool EditorSession::initialize(LoadedDocument loaded)
{
    QString errorMessage;
    if (!m_document->initialize(std::move(loaded), &errorMessage)) {
        emit errorOccurred(errorMessage);
        return false;
    }
    m_cursor->setPosition(0);
    considerStorageCompaction();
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
Renderer* EditorSession::renderer() { return m_renderer.get(); }
HighlightStore* EditorSession::highlightStore() { return m_highlightStore.get(); }
SearchState* EditorSession::searchState() { return m_searchState.get(); }
#ifdef QT_TESTLIB_LIB
DocumentModel* EditorSession::mutableDocumentForTests() { return m_document.get(); }
EditorViewLayout* EditorSession::viewportController() { return m_viewLayout.get(); }
EditorViewLayout* EditorSession::layoutEngine() { return m_viewLayout.get(); }
bool EditorSession::canUndo() const { return m_undoManager->canUndo(); }
bool EditorSession::canRedo() const { return m_undoManager->canRedo(); }
bool EditorSession::storageCompactionRunning() const { return m_storageCompactionRunning; }
#endif

void EditorSession::render(QPainter* painter,
                           const QRectF& exposedRect,
                           qreal devicePixelRatio)
{
    if (!painter) {
        return;
    }
    prepareVisibleHighlights();
    const RenderContext context = buildRenderContext(exposedRect, devicePixelRatio);
    m_renderer->paint(*painter, context);
}

QRectF EditorSession::inputMethodCursorRect() const
{
    QRectF rect = m_viewLayout->cursorRect(m_cursor->position());
    if (!m_preeditText.isEmpty()) {
        rect.translate(m_preeditCursor * m_viewLayout->charWidth(), 0.0);
    }
    return rect;
}

QFont EditorSession::editorFont() const
{
    return m_viewLayout->editorFont();
}

RenderContext EditorSession::buildRenderContext(const QRectF& exposedRect,
                                                qreal devicePixelRatio) const
{
    RenderContext context;
    context.exposedRect = exposedRect;
    context.devicePixelRatio = devicePixelRatio;
    context.font = m_viewLayout->editorFont();
    context.lineHeight = m_viewLayout->lineHeight();
    context.gutterWidth = m_viewLayout->gutterWidth();
    context.gutterRect = QRectF(0.0, 0.0,
                                context.gutterWidth,
                                m_viewLayout->viewportSize().height());
    context.textClipRect = QRectF(
        context.gutterWidth,
        0.0,
        std::max<qreal>(0.0,
            m_viewLayout->viewportSize().width() - context.gutterWidth),
        m_viewLayout->viewportSize().height());
    const int cursorLine = m_document->lineFromOffset(m_cursor->position());
    context.currentLineRect = QRectF(
        0.0,
        m_viewLayout->lineToY(cursorLine),
        m_viewLayout->viewportSize().width(),
        context.lineHeight);
    context.cursorRect = m_viewLayout->cursorRect(m_cursor->position());
    context.selectionRects = m_viewLayout->selectionRects(m_cursor->selection());

    const VisibleTextRange visible = m_viewLayout->visibleTextRange();
    const QFontMetricsF metrics(context.font);
    context.lines.reserve(std::max(0, visible.lastLine - visible.firstLine + 1));
    for (int line = visible.firstLine; line <= visible.lastLine; ++line) {
        RenderLine renderLine;
        renderLine.lineNumber = line + 1;
        const qreal y = m_viewLayout->lineToY(line);
        renderLine.numberRect = QRectF(
            0.0, y, context.gutterWidth - 10.0, context.lineHeight);
        const int lineLength = m_document->lineLength(line);
        if (visible.firstColumn < lineLength && visible.columnCount > 0) {
            const int take = std::min(
                visible.columnCount, lineLength - visible.firstColumn);
            renderLine.text = m_document->lineTextRange(
                line, visible.firstColumn, take);
            renderLine.textPosition = QPointF(
                context.gutterWidth
                    + visible.firstColumn * m_viewLayout->charWidth()
                    - m_viewLayout->scrollX(),
                y + (context.lineHeight - metrics.height()) / 2.0);
            const QVector<Token>& tokens = m_highlightStore->tokensForVisibleText(
                line, visible.firstColumn, renderLine.text);
            const int visibleEnd = visible.firstColumn + renderLine.text.length();
            renderLine.formats.reserve(tokens.size());
            for (const Token& token : tokens) {
                const int start = std::max(token.startColumn, visible.firstColumn);
                const int end = std::min(token.startColumn + token.length, visibleEnd);
                if (end <= start) {
                    continue;
                }
                RenderFormatRange format;
                format.start = start - visible.firstColumn;
                format.length = end - start;
                format.color = token.color;
                renderLine.formats.append(format);
            }
        }
        context.lines.append(std::move(renderLine));
    }

    if (visible.lastLine >= visible.firstLine) {
        const int visibleStart = m_document->lineStartOffset(visible.firstLine);
        const int visibleEnd = m_document->lineEndOffset(visible.lastLine) + 1;
        const QVector<SearchMatch>& matches = m_searchState->matches();
        auto it = std::lower_bound(
            matches.cbegin(), matches.cend(), visibleStart,
            [](const SearchMatch& match, int offset) {
                return match.offset + match.length <= offset;
            });
        for (; it != matches.cend() && it->offset <= visibleEnd; ++it) {
            SelectionRange range;
            range.anchor = it->offset;
            range.head = it->offset + it->length;
            const bool current = static_cast<int>(
                std::distance(matches.cbegin(), it)) == m_searchState->currentIndex();
            for (const QRectF& rect : m_viewLayout->selectionRects(range)) {
                context.searchRects.append({ rect, current });
            }
        }
    }

    if (!m_preeditText.isEmpty()) {
        const QRectF base = m_viewLayout->cursorRect(m_cursor->position());
        const qreal width = std::max<qreal>(
            m_viewLayout->charWidth(),
            m_preeditText.length() * m_viewLayout->charWidth());
        context.preedit.text = m_preeditText;
        context.preedit.rect = QRectF(
            base.x(), base.y() - 2.0, width, context.lineHeight);
        context.preedit.cursorRect = base.translated(
            m_preeditCursor * m_viewLayout->charWidth(), 0.0);
    }
    return context;
}

int EditorSession::positionAt(const QPointF& point) const
{
    return m_viewLayout->positionAt(point);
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
    m_parserService->prepareVisibleRange(m_viewLayout->visibleTextRange());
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

    SelectionRange after;
    after.anchor = offset + normalized.length();
    after.head = after.anchor;
    std::unique_ptr<ReplaceCommand> command;
    if (removedLength == 0) {
        command = ReplaceCommand::insert(offset, normalized, selection, after);
    } else {
        command = ReplaceCommand::replace(offset,
                                          removedLength,
                                          normalized,
                                          selection,
                                          after);
    }
    applyCommand(std::move(command));
}

void EditorSession::insertSlice(const TextSlice& text)
{
    if (!m_enabled || text.isEmpty()) {
        return;
    }
    const SelectionRange selection = m_cursor->snapshot().selection;
    const int offset = selection.start();
    const int removedLength = selection.end() - selection.start();
    SelectionRange after;
    after.anchor = offset + text.length();
    after.head = after.anchor;
    applyCommand(ReplaceCommand::replaceSlice(
        offset, removedLength, text, selection, after));
}

void EditorSession::deleteBackward()
{
    if (!m_enabled) {
        return;
    }
    const SelectionRange selection = m_cursor->snapshot().selection;
    int offset = selection.start();
    int removedLength = selection.end() - selection.start();
    if (removedLength == 0) {
        if (selection.cursorOffset() <= 0) {
            return;
        }
        offset = selection.cursorOffset() - 1;
        removedLength = 1;
    }
    SelectionRange after;
    after.anchor = offset;
    after.head = offset;
    applyCommand(ReplaceCommand::erase(offset, removedLength, selection, after));
}

void EditorSession::deleteForward()
{
    if (!m_enabled) {
        return;
    }
    const SelectionRange selection = m_cursor->snapshot().selection;
    int offset = selection.start();
    int removedLength = selection.end() - selection.start();
    if (removedLength == 0) {
        if (selection.cursorOffset() >= m_document->length()) {
            return;
        }
        offset = selection.cursorOffset();
        removedLength = 1;
    }
    SelectionRange after;
    after.anchor = offset;
    after.head = offset;
    applyCommand(ReplaceCommand::erase(offset, removedLength, selection, after));
}

void EditorSession::replaceRange(int offset, int length, const QString& text)
{
    if (!m_enabled) {
        return;
    }
    offset = std::max(0, std::min(offset, m_document->length()));
    length = std::max(0, std::min(length, m_document->length() - offset));
    const QString normalized = normalizeLineEndings(text);
    const SelectionRange before = m_cursor->snapshot().selection;
    SelectionRange after;
    after.anchor = offset + normalized.length();
    after.head = after.anchor;
    applyCommand(ReplaceCommand::replace(offset, length, normalized, before, after));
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
    const SelectionRange before = m_cursor->snapshot().selection;
    SelectionRange after;
    after.anchor = clampedRanges.first().first + normalized.length();
    after.head = after.anchor;
    applyCommand(std::unique_ptr<EditCommand>(
        new MultiReplaceCommand(clampedRanges, normalized, before, after)));
}

TextSlice EditorSession::selectedSlice() const
{
    const SelectionRange selection = m_cursor->selection();
    return m_document->slice(selection.start(), selection.end() - selection.start());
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

void EditorSession::updateSelectionFromPoint(const QPointF& point)
{
    if (!m_enabled || !m_multiSelectMode) {
        return;
    }
    const int anchor = m_cursor->anchor();
    const int requested = positionAt(point);
    const int maximumSelection = EditorLimits::maximumSelectionQChars();
    const int target = std::max(anchor - maximumSelection,
                                std::min(anchor + maximumSelection,
                                         requested));
    m_cursor->setPosition(target, SelectionMode::Extend);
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
int EditorSession::searchResultCount() const { return m_searchState->count(); }
int EditorSession::currentSearchIndex() const { return m_searchState->currentIndex(); }

QString EditorSession::searchSummary() const
{
    if (m_searchState->queryTooLong()) {
        return QStringLiteral("查询过长（上限 %1 个字符）")
            .arg(EditorLimits::MaximumSearchQueryLength);
    }
    if (m_searchState->count() <= 0) {
        return m_searchState->isSearching() ? QStringLiteral("搜索中...")
                                            : QStringLiteral("0/0");
    }
    const QString total = m_searchState->isLimited()
        ? QStringLiteral("%1+").arg(m_searchState->count())
        : QString::number(m_searchState->count());
    return QStringLiteral("%1/%2")
        .arg(m_searchState->currentIndex() + 1)
        .arg(total);
}

int EditorSession::maximumSearchQueryLength() const
{
    return EditorLimits::MaximumSearchQueryLength;
}

bool EditorSession::canReplaceAll() const
{
    const int count = m_searchState->count();
    return !m_searchState->isSearching()
        && count > 0
        && count <= MaxReplaceAllMatches
        && !m_searchState->isLimited();
}

int EditorSession::replaceAllLimit() const { return MaxReplaceAllMatches; }

QString EditorSession::replaceAllStatus() const
{
    const int count = m_searchState->count();
    if (m_searchState->isSearching()) {
        return QStringLiteral("正在查找，请稍候。");
    }
    if (count <= 0) {
        return {};
    }
    if (count > MaxReplaceAllMatches || m_searchState->isLimited()) {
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
    copySelectionToClipboard();
}

void EditorSession::cutSelection()
{
    if (!m_enabled) {
        return;
    }
    if (copySelectionToClipboard()) {
        deleteSelection();
    }
}

void EditorSession::pasteText(const QString& text)
{
    if (!m_enabled
        || !EditorLimits::interactiveOperationFits(
            m_cursor->selectionEnd() - m_cursor->selectionStart(), text.length())) {
        if (m_enabled) {
            emit errorOccurred(QStringLiteral("Operation exceeds the 1 MiB limit."));
        }
        return;
    }
    insertText(text);
}

void EditorSession::pasteFromClipboard()
{
    if (!m_enabled) {
        return;
    }
    QClipboard* clipboard = QGuiApplication::clipboard();
    if (!clipboard) {
        return;
    }
    const QMimeData* mimeData = clipboard->mimeData();
    const auto* sliceMimeData = dynamic_cast<const TextSliceMimeData*>(mimeData);
    if (sliceMimeData) {
        if (!EditorLimits::interactiveOperationFits(
                m_cursor->selectionEnd() - m_cursor->selectionStart(),
                sliceMimeData->textSlice().length())) {
            emit errorOccurred(QStringLiteral("Paste exceeds the 1 MiB limit."));
            return;
        }
        insertSlice(sliceMimeData->textSlice());
    } else {
        const qint64 nativeBytes = nativeClipboardUnicodeBytes();
#ifdef Q_OS_WIN
        if (nativeBytes < 0
            || nativeBytes > EditorLimits::MaximumInteractiveOperationBytes
                + static_cast<qint64>(sizeof(wchar_t))) {
            emit errorOccurred(QStringLiteral("Paste exceeds the 1 MiB limit or clipboard size is unavailable."));
            return;
        }
#endif
        pasteText(clipboard->text());
    }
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
        startSearch(query);
    }
}

void EditorSession::endSearch()
{
    m_searchRefreshTimer.stop();
    m_pendingSearch.valid = false;
    cancelSearchTask();
    ++m_nextSearchRequestId;
    m_searchState->clearSearch();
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
    if (m_searchState->nextPageAvailable()
        && m_searchState->hasCurrentMatch()
        && m_searchState->currentIndex() == m_searchState->storedCount() - 1) {
        const SearchMatch match = m_searchState->currentMatch();
        startSearch(m_searchState->query(),
                    match.offset + std::max(1, match.length));
        return;
    }
    if (m_searchState->next()) {
        selectSearchMatch();
        emit searchChanged();
        emit repaintRequested();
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
    if (m_searchState->previousPageAvailable()
        && m_searchState->hasCurrentMatch()
        && m_searchState->currentIndex() == 0) {
        startSearch(m_searchState->query(),
                    0,
                    m_searchState->currentMatch().offset,
                    true);
        return;
    }
    if (m_searchState->previous()) {
        selectSearchMatch();
        emit searchChanged();
        emit repaintRequested();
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
    const bool continueLimitedSearch = m_searchState->isLimited();
    const QVector<SearchMatch> previousMatches = m_searchState->matches();
    const int previousCurrentIndex = m_searchState->currentIndex();
    const int nextSearchOffset = match.offset + replacement.length();
    const int revisionBefore = m_document->revision();
    replaceRange(match.offset, match.length, replacement);
    if (m_document->revision() == revisionBefore) {
        return;
    }
    if (continueLimitedSearch) {
        startSearch(query, nextSearchOffset);
    } else if (!applyIncrementalSearchReplacement(query,
                                                   previousMatches,
                                                   previousCurrentIndex,
                                                   match.offset,
                                                   match.length,
                                                   replacement.length())) {
        findText(query);
    }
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
    if (!canReplaceAll()) {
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
    findText(query);
}

void EditorSession::applyCommand(std::unique_ptr<EditCommand> command)
{
    if (!command || m_shuttingDown || !m_enabled) {
        return;
    }
    const EditFootprint footprint = command->footprint(EditDirection::Redo,
                                                       *m_document);
    if (!EditorLimits::interactiveOperationFits(footprint.removedLength,
                                                footprint.insertedLength)) {
        emit errorOccurred(QStringLiteral("Operation exceeds the 1 MiB limit."));
        return;
    }
    cancelStorageCompaction();
    EditResult result = m_undoManager->execute(std::move(command), *m_document);
    finishEdit(result);
}

void EditorSession::applyHistory(EditDirection direction)
{
    const bool redo = direction == EditDirection::Redo;
    const EditFootprint footprint = redo
        ? m_undoManager->nextRedoFootprint(*m_document)
        : m_undoManager->nextUndoFootprint(*m_document);
    if (!m_enabled
        || !EditorLimits::interactiveOperationFits(footprint.removedLength,
                                                   footprint.insertedLength)) {
        if (m_enabled) {
            emit errorOccurred(QStringLiteral("History operation exceeds the 1 MiB limit."));
        }
        return;
    }
    cancelStorageCompaction();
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
    m_cursor->notifyDocumentChanged();
    if (result.hasSuggestedSelection) {
        m_cursor->setSelection(result.suggestedSelection);
    }
    m_parserService->scheduleParse(result.changes);
    m_pendingSearch.valid = false;
    cancelSearchTask();
    ++m_nextSearchRequestId;
    m_cachedSearchSnapshot = TextSnapshot();
    m_cachedSearchSnapshotRevision = -1;
    m_searchState->invalidateResults(m_document->revision());
    if (!m_searchState->query().isEmpty() && !m_searchState->queryTooLong()) {
        m_searchRefreshTimer.start();
    }
    m_viewLayout->updateVisibleRange();
    considerStorageCompaction();
    if (result.historyChanged) {
        emit historyChanged();
    }
    emit loadingChanged();
    emit searchChanged();
    emit scrollChanged();
    emit repaintRequested();
}

bool EditorSession::copySelectionToClipboard()
{
    if (!m_enabled || !hasSelection()) {
        return false;
    }
    const qint64 characters = m_cursor->selectionEnd() - m_cursor->selectionStart();
    if (EditorLimits::utf16Bytes(characters)
        > EditorLimits::MaximumInteractiveOperationBytes) {
        emit errorOccurred(QStringLiteral("Copy exceeds the 1 MiB limit."));
        return false;
    }
    if (setClipboardTextSlice(selectedSlice())) {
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
                                int startOffset,
                                int endOffset,
                                bool keepLastMatches)
{
    m_searchRefreshTimer.stop();
    const int requestId = ++m_nextSearchRequestId;
    const bool queryTooLong = query.length() > EditorLimits::MaximumSearchQueryLength;
    m_searchState->setQueryTooLong(queryTooLong);
    m_searchState->begin(query, requestId, m_document->revision());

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
        m_pendingSearch.startOffset = startOffset;
        m_pendingSearch.endOffset = endOffset;
        m_pendingSearch.keepLastMatches = keepLastMatches;
        m_pendingSearch.valid = true;
        emit loadingChanged();
        emit searchChanged();
        emit repaintRequested();
        return;
    }

    launchSearch(query,
                 requestId,
                 m_document->revision(),
                 startOffset,
                 endOffset,
                 keepLastMatches);
}

void EditorSession::launchSearch(const QString& query,
                                 int requestId,
                                 int revision,
                                 int startOffset,
                                 int endOffset,
                                 bool keepLastMatches)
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

    if (m_cachedSearchSnapshotRevision != m_document->revision()) {
        m_cachedSearchSnapshot = m_document->createSearchSnapshot();
        m_cachedSearchSnapshotRevision = m_document->revision();
    }

    SearchRequest request;
    request.snapshot = m_cachedSearchSnapshot;
    request.query = query;
    request.requestId = requestId;
    request.maximumStoredMatches = MaxReplaceAllMatches;
    request.startOffset = std::max(0, std::min(startOffset, m_document->length()));
    request.endOffset = endOffset < 0
        ? -1
        : std::max(0, std::min(endOffset, m_document->length()));
    request.keepLastMatches = keepLastMatches;
    m_searchTaskRunning = true;
    m_searchCancelFlag = std::make_shared<std::atomic_bool>(false);
    const auto cancelFlag = m_searchCancelFlag;
    const auto taskRetention = m_searchTaskToken;
    if (!m_async) {
        handleSearchResult(SearchEngine::search(request, cancelFlag));
        return;
    }
    m_searchTaskId = m_async->submit<SearchResult>(
        QStringLiteral("search"),
        [request, cancelFlag, taskRetention]() {
            Q_UNUSED(taskRetention);
            return SearchEngine::search(request, cancelFlag);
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
    m_searchTaskRunning = false;
    m_searchTaskId = -1;
    m_searchCancelFlag.reset();
    if (m_pendingSearch.valid) {
        const PendingSearch pending = m_pendingSearch;
        m_pendingSearch.valid = false;
        launchSearch(pending.query,
                     pending.requestId,
                     pending.revision,
                     pending.startOffset,
                     pending.endOffset,
                     pending.keepLastMatches);
        return;
    }
    const bool applied = result.revision == m_document->revision()
        && m_searchState->applyResult(result);
    if (applied) {
        selectSearchMatch();
    }
    emit loadingChanged();
    emit searchChanged();
    emit repaintRequested();
    m_searchTaskToken.reset();
}

void EditorSession::cancelSearchTask()
{
    if (m_searchCancelFlag) {
        m_searchCancelFlag->store(true, std::memory_order_relaxed);
    }
}

bool EditorSession::applyIncrementalSearchReplacement(
    const QString& query,
    const QVector<SearchMatch>& previousMatches,
    int previousCurrentIndex,
    int offset,
    int removedLength,
    int replacementLength)
{
    if (query.isEmpty() || previousCurrentIndex < 0
        || previousCurrentIndex >= previousMatches.size()
        || removedLength != query.length()) {
        return false;
    }
    const SearchMatch replacedMatch = previousMatches.at(previousCurrentIndex);
    if (replacedMatch.offset != offset || replacedMatch.length != removedLength) {
        return false;
    }

    const int queryLength = query.length();
    const int newEnd = offset + std::max(0, replacementLength);
    const int contextStart = std::max(0, offset - queryLength + 1);
    const qint64 requestedContextEnd = static_cast<qint64>(newEnd)
        + queryLength - 1;
    const int contextEnd = static_cast<int>(std::min<qint64>(
        m_document->length(), requestedContextEnd));
    const QString context = m_document->text(contextStart,
                                              std::max(0, contextEnd - contextStart));
    int localMatch = context.indexOf(query, 0, Qt::CaseInsensitive);
    while (localMatch >= 0) {
        const int globalMatch = contextStart + localMatch;
        if (globalMatch < newEnd && globalMatch + queryLength > offset) {
            return false;
        }
        localMatch = context.indexOf(query, localMatch + 1, Qt::CaseInsensitive);
    }

    QVector<SearchMatch> updatedMatches;
    updatedMatches.reserve(std::max(0, previousMatches.size() - 1));
    const int delta = replacementLength - removedLength;
    for (int i = 0; i < previousMatches.size(); ++i) {
        if (i == previousCurrentIndex) {
            continue;
        }
        SearchMatch match = previousMatches.at(i);
        if (i > previousCurrentIndex) {
            match.offset += delta;
        }
        updatedMatches.append(match);
    }

    m_searchRefreshTimer.stop();
    m_pendingSearch.valid = false;
    cancelSearchTask();
    const int requestId = ++m_nextSearchRequestId;
    m_searchState->setQueryTooLong(false);
    m_searchState->begin(query, requestId, m_document->revision());
    SearchResult result;
    result.query = query;
    result.matches = updatedMatches;
    result.totalCount = updatedMatches.size();
    result.revision = m_document->revision();
    result.requestId = requestId;
    result.initialIndex = updatedMatches.isEmpty()
        ? 0
        : (previousCurrentIndex < updatedMatches.size() ? previousCurrentIndex : 0);
    const bool applied = m_searchState->applyResult(result);
    if (applied) {
        selectSearchMatch();
        emit loadingChanged();
        emit searchChanged();
        emit repaintRequested();
    }
    return applied;
}

void EditorSession::selectSearchMatch()
{
    if (!m_searchState->hasCurrentMatch()) {
        return;
    }
    const SearchMatch match = m_searchState->currentMatch();
    m_cursor->selectRange(match.offset, match.offset + match.length);
    m_viewLayout->updateVisibleRange();
}
