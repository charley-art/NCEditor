#include "session/EditorSession.h"

#include "clipboard/EditorClipboard.h"
#include "commands/EditCommand.h"
#include "cursor/EditorCursor.h"
#include "decorations/TextDecorationStore.h"
#include "document/DocumentModel.h"
#include "editing/EditorLimits.h"
#include "layout/EditorViewLayout.h"
#include "parsing/ParserService.h"
#include "rendering/RenderFrame.h"
#include "search/CurrentFindSession.h"
#include "search/SearchEngine.h"

#include <QThread>

#include <algorithm>
#include <cmath>
#include <limits>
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
                emit m_session.frameInvalidated();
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
        const EditorLayoutSnapshot& layout)
    {
        if (m_query.isEmpty()
            || m_revision != layout.documentRevision
            || layout.lines.isEmpty()) {
            invalidateVisibleDecorations();
            return;
        }

        const int margin =
            std::max(0, m_query.length() - 1);
        const int visibleStart =
            layout.visibleStartOffset;
        const int visibleEnd =
            layout.visibleEndOffset;
        if (m_visibleQuery == m_query
            && m_visibleRevision
                == layout.documentRevision
            && m_visibleStart == visibleStart
            && m_visibleEnd == visibleEnd) {
            return;
        }

        const TextSnapshot snapshot =
            m_session.m_document->createSearchSnapshot();
        QVector<TextDecoration> decorations;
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
                m_session.m_document->length(),
                sliceEnd + margin);
            const QVector<SearchMatch> matches =
                SearchEngine::findInRange(
                    snapshot,
                    m_query,
                    searchStart,
                    searchEnd,
                    4096);
            for (const SearchMatch& match : matches) {
                if (match.offset + match.length
                        <= sliceStart
                    || match.offset >= sliceEnd
                    || (match.offset
                            == lastDecorationOffset
                        && match.length
                            == lastDecorationLength)) {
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
                lastDecorationOffset = match.offset;
                lastDecorationLength = match.length;
            }
        }
        m_session.m_decorationStore->replace(
            DecorationSource::Search,
            layout.documentRevision,
            decorations);
        m_visibleQuery = m_query;
        m_visibleRevision = layout.documentRevision;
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
    , m_viewConfig(new EditorViewConfig)
    , m_viewLayout(new EditorViewLayout(
          *m_document, m_viewConfig->layout))
    , m_parserService(new ParserService)
    , m_decorationStore(new TextDecorationStore)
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
        emit frameInvalidated();
        emit inputMethodStateChanged();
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
    m_preeditText.clear();
    m_preeditCursor = 0;
    m_viewLayout->reset();
    emit scrollChanged();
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
bool EditorSession::canUndo() const { return m_document->canUndo(); }
bool EditorSession::canRedo() const { return m_document->canRedo(); }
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
                    emit errorOccurred(EditorErrorCode::WrongThread);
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
    // Syntax highlighting is intentionally disabled until NC parsing
    // becomes an active product requirement.
    // state.decorations =
    //     m_decorationStore->decorationsInRange(
    //         DecorationSource::Syntax,
    //         layout.visibleStartOffset,
    //         layout.visibleEndOffset,
    //         layout.documentRevision);
    state.decorations =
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

int EditorSession::editorFontPixelSize() const
{
    return m_viewLayout->fontPixelSize();
}

void EditorSession::setEditorFontPixelSize(int pixelSize)
{
    if (!m_enabled
        || !m_viewLayout->setFontPixelSize(
            pixelSize, m_cursor->position())) {
        return;
    }
    m_viewConfig->layout.font = m_viewLayout->editorFont();
    m_viewLayout->ensureOffsetVisible(m_cursor->position());
    emit editorFontPixelSizeChanged();
    notifyViewportChanged();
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
    // Syntax parsing remains compiled but is intentionally disconnected
    // from the active rendering path for now.
    // QVector<TextDecoration> syntaxDecorations;
    // for (const PreparedLine& line : layout.lines) {
    //     if (line.visibleText.isEmpty()) {
    //         continue;
    //     }
    //     const int textOffset =
    //         line.lineStartOffset + line.firstColumn;
    //     syntaxDecorations += m_parserService->parseVisibleText(
    //         textOffset,
    //         line.visibleText);
    // }
    // m_decorationStore->replace(
    //     DecorationSource::Syntax,
    //     layout.documentRevision,
    //     syntaxDecorations);
    m_decorationStore->clear(DecorationSource::Syntax);
    m_findTarget->prepareVisibleDecorations(layout);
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
    emit frameInvalidated();
    emit inputMethodStateChanged();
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
    if (!enabled) {
        setPreeditText(QString(), 0);
    }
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
    emit inputMethodStateChanged();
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
