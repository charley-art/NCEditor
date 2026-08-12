#include "presentation/EditorLineWindowModel.h"

#include "cursor/EditorCursor.h"
#include "decorations/TextDecoration.h"
#include "decorations/TextDecorationStore.h"
#include "document/TextDocumentReader.h"

#include <QTimer>

#include <algorithm>
#include <cmath>

EditorLineWindowModel::EditorLineWindowModel(
    const TextDocumentReader& document,
    const EditorCursor& cursor,
    const TextDecorationStore& decorations,
    QObject* parent)
    : QAbstractListModel(parent)
    , m_document(document)
    , m_cursor(cursor)
    , m_decorations(decorations)
{
    connect(
        &m_cursor,
        &EditorCursor::changed,
        this,
        [this]() {
            ensureCursorLineVisible();
            emit activeLineChanged();
            emit viewportChanged();
            scheduleRefresh();
        });
    refresh();
}

int EditorLineWindowModel::rowCount(
    const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : m_lines.size();
}

QVariant EditorLineWindowModel::data(
    const QModelIndex& index,
    int role) const
{
    if (!index.isValid()
        || index.row() < 0
        || index.row() >= m_lines.size()) {
        return QVariant();
    }
    const LineData& line = m_lines.at(index.row());
    switch (role) {
    case DocumentLineRole:
        return line.documentLine;
    case LineNumberRole:
        return line.documentLine + 1;
    case LineStartOffsetRole:
        return line.lineStartOffset;
    case PlainTextRole:
        return line.plainText;
    case SearchRangesRole:
        return line.searchRanges;
    case CurrentLineRole:
        return line.currentLine;
    case CursorColumnRole:
        return line.cursorColumn;
    case SelectionStartRole:
        return line.selectionStart;
    case SelectionEndRole:
        return line.selectionEnd;
    case SelectionIncludesNewlineRole:
        return line.selectionIncludesNewline;
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> EditorLineWindowModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles.insert(DocumentLineRole, "documentLine");
    roles.insert(LineNumberRole, "lineNumber");
    roles.insert(LineStartOffsetRole, "lineStartOffset");
    roles.insert(PlainTextRole, "plainText");
    roles.insert(SearchRangesRole, "searchRanges");
    roles.insert(CurrentLineRole, "currentLine");
    roles.insert(CursorColumnRole, "cursorColumn");
    roles.insert(SelectionStartRole, "selectionStart");
    roles.insert(SelectionEndRole, "selectionEnd");
    roles.insert(
        SelectionIncludesNewlineRole,
        "selectionIncludesNewline");
    return roles;
}

int EditorLineWindowModel::windowStartLine() const
{
    return m_windowStartLine;
}

int EditorLineWindowModel::visibleLineCount() const
{
    return m_visibleLineCount;
}

int EditorLineWindowModel::totalLineCount() const
{
    return m_totalLineCount;
}

qreal EditorLineWindowModel::contentY() const
{
    return m_contentY;
}

qreal EditorLineWindowModel::lineHeight() const
{
    return m_lineHeight;
}

qreal EditorLineWindowModel::verticalScrollPosition() const
{
    const qreal maximum = maximumScrollY();
    return maximum <= 0.0
        ? 0.0
        : clampUnit(m_scrollY / maximum);
}

void EditorLineWindowModel::setVerticalScrollPosition(
    qreal position)
{
    if (setScrollY(clampUnit(position) * maximumScrollY())) {
        refresh();
    }
}

qreal EditorLineWindowModel::verticalScrollSize() const
{
    const qreal contentHeight = std::max<qreal>(
        1.0,
        static_cast<qreal>(
            std::max(1, m_document.lineCount()))
            * m_lineHeight);
    return clampUnit(m_viewportHeight / contentHeight);
}

QString EditorLineWindowModel::scrollSummary() const
{
    const int lines = std::max(0, m_document.lineCount());
    if (lines <= 0) {
        return QStringLiteral("0/0 (0%)");
    }
    const int percent = static_cast<int>(
        std::round(verticalScrollPosition() * 100.0));
    return QStringLiteral("%1/%2 (%3%)")
        .arg(currentLine() + 1)
        .arg(lines)
        .arg(percent);
}

int EditorLineWindowModel::currentLine() const
{
    return m_cursor.line();
}

int EditorLineWindowModel::currentColumn() const
{
    return m_cursor.column();
}

QString EditorLineWindowModel::activeLineText() const
{
    const int line = currentLine();
    const int start = m_document.lineStartOffset(line);
    const int end = m_document.lineEndOffset(line);
    return m_document.text(start, end - start);
}

int EditorLineWindowModel::activeLineStartOffset() const
{
    return m_document.lineStartOffset(currentLine());
}

int EditorLineWindowModel::activeLineSelectionStart() const
{
    const int lineStart = activeLineStartOffset();
    const int lineEnd =
        m_document.lineEndOffset(currentLine());
    return std::max(
        0,
        std::min(lineEnd, m_cursor.selectionStart())
            - lineStart);
}

int EditorLineWindowModel::activeLineSelectionEnd() const
{
    const int lineStart = activeLineStartOffset();
    const int lineEnd =
        m_document.lineEndOffset(currentLine());
    return std::max(
        0,
        std::min(lineEnd, m_cursor.selectionEnd())
            - lineStart);
}

int EditorLineWindowModel::firstVisibleLine() const
{
    return m_firstVisibleLine;
}

int EditorLineWindowModel::lastVisibleLine() const
{
    return m_lastVisibleLine;
}

int EditorLineWindowModel::pageLineCount() const
{
    return std::max(
        1,
        static_cast<int>(
            std::floor(
                m_viewportHeight
                / std::max<qreal>(1.0, m_lineHeight))));
}

void EditorLineWindowModel::setViewportMetrics(
    qreal viewportHeight,
    qreal lineHeightValue)
{
    viewportHeight = std::max<qreal>(
        0.0, viewportHeight);
    lineHeightValue = std::max<qreal>(
        1.0, lineHeightValue);
    if (qFuzzyCompare(m_viewportHeight + 1.0,
                      viewportHeight + 1.0)
        && qFuzzyCompare(m_lineHeight + 1.0,
                         lineHeightValue + 1.0)) {
        return;
    }
    m_viewportHeight = viewportHeight;
    m_lineHeight = lineHeightValue;
    setScrollY(m_scrollY);
    ensureCursorLineVisible();
    refresh();
}

void EditorLineWindowModel::setViewportMetricsAround(
    qreal viewportHeight,
    qreal lineHeightValue,
    qreal anchorViewportY)
{
    viewportHeight = std::max<qreal>(
        0.0, viewportHeight);
    lineHeightValue = std::max<qreal>(
        1.0, lineHeightValue);
    anchorViewportY = std::max<qreal>(
        0.0,
        std::min(viewportHeight, anchorViewportY));
    if (qFuzzyCompare(m_viewportHeight + 1.0,
                      viewportHeight + 1.0)
        && qFuzzyCompare(m_lineHeight + 1.0,
                         lineHeightValue + 1.0)) {
        return;
    }

    const qreal oldLineHeight = std::max<qreal>(
        1.0, m_lineHeight);
    const qreal anchorLinePosition =
        (m_scrollY + anchorViewportY)
        / oldLineHeight;
    m_viewportHeight = viewportHeight;
    m_lineHeight = lineHeightValue;
    setScrollY(
        anchorLinePosition * m_lineHeight
        - anchorViewportY);
    refresh();
}

void EditorLineWindowModel::scrollByPixels(qreal deltaY)
{
    if (setScrollY(m_scrollY + deltaY)) {
        refresh();
    }
}

void EditorLineWindowModel::resetViewport()
{
    m_scrollY = 0.0;
    refresh();
}

void EditorLineWindowModel::notifyDocumentChanged()
{
    setScrollY(m_scrollY);
    ensureCursorLineVisible();
    emit activeLineChanged();
    emit viewportChanged();
    scheduleRefresh();
}

void EditorLineWindowModel::invalidateDecorations()
{
    scheduleRefresh();
}

void EditorLineWindowModel::refresh()
{
    const int totalLines = std::max(1, m_document.lineCount());
    const qreal safeLineHeight = std::max<qreal>(
        1.0, m_lineHeight);
    const int visibleLines = std::max(
        1,
        static_cast<int>(std::ceil(
            m_viewportHeight
            / safeLineHeight)) + 1);
    const int desiredRows = std::min(
        totalLines,
        visibleLines * 2 + 2);
    const int firstVisible = std::max(
        0,
        std::min(totalLines - 1,
                 static_cast<int>(
                     std::floor(
                         m_scrollY
                         / safeLineHeight))));
    const int lastVisible = std::min(
        totalLines - 1,
        firstVisible + visibleLines);
    const int maximumStart =
        std::max(0, totalLines - desiredRows);
    const int windowStart = std::max(
        0,
        std::min(maximumStart,
                 firstVisible
                     - visibleLines / 2));
    const qreal nextContentY = std::max<qreal>(
        0.0,
        m_scrollY
            - windowStart * safeLineHeight);
    const int cursorLine = m_cursor.line();
    const int selectionStart =
        m_cursor.selectionStart();
    const int selectionEnd =
        m_cursor.selectionEnd();
    const bool hasSearchDecorations =
        m_decorations.decorationCount(
            DecorationSource::Search) > 0;
    QVector<LineData> next =
        buildWindow(
            windowStart,
            desiredRows,
            cursorLine,
            selectionStart,
            selectionEnd,
            hasSearchDecorations);

    const bool countChanged =
        next.size() != m_lines.size();
    const bool windowChangedValue =
        m_windowStartLine != windowStart
        || m_visibleLineCount != visibleLines
        || m_totalLineCount != totalLines
        || !qFuzzyCompare(m_contentY + 1.0,
                          nextContentY + 1.0);
    if (countChanged) {
        beginResetModel();
        m_lines = std::move(next);
        endResetModel();
    } else {
        m_lines = std::move(next);
        if (!m_lines.isEmpty()) {
            emit dataChanged(
                index(0),
                index(m_lines.size() - 1));
        }
    }
    m_windowStartLine = windowStart;
    m_visibleLineCount = visibleLines;
    m_totalLineCount = totalLines;
    const bool visibleRangeChanged =
        m_firstVisibleLine != firstVisible
        || m_lastVisibleLine != lastVisible;
    m_firstVisibleLine = firstVisible;
    m_lastVisibleLine = lastVisible;
    m_contentY = nextContentY;
    if (windowChangedValue || countChanged) {
        emit windowChanged();
    }
    emit viewportChanged();
    if (visibleRangeChanged || countChanged) {
        emit visibleLineRangeChanged(
            m_firstVisibleLine,
            m_lastVisibleLine,
            m_document.revision());
    }
}

QVector<EditorLineWindowModel::LineData>
EditorLineWindowModel::buildWindow(
    int windowStart,
    int rowCountValue,
    int cursorLine,
    int selectionStart,
    int selectionEnd,
    bool hasSearchDecorations) const
{
    QVector<LineData> result;
    result.reserve(rowCountValue);
    for (int row = 0; row < rowCountValue; ++row) {
        result.append(buildLine(
            windowStart + row,
            cursorLine,
            selectionStart,
            selectionEnd,
            hasSearchDecorations));
    }
    return result;
}

EditorLineWindowModel::LineData
EditorLineWindowModel::buildLine(
    int documentLine,
    int cursorLine,
    int selectionStart,
    int selectionEnd,
    bool hasSearchDecorations) const
{
    LineData line;
    line.documentLine = documentLine;
    line.lineStartOffset =
        m_document.lineStartOffset(documentLine);
    const int lineEnd =
        m_document.lineEndOffset(documentLine);
    line.plainText = m_document.text(
        line.lineStartOffset,
        lineEnd - line.lineStartOffset);
    if (hasSearchDecorations) {
        line.searchRanges = buildSearchRanges(
            line.lineStartOffset,
            lineEnd);
    }

    line.currentLine =
        cursorLine == documentLine;
    if (line.currentLine) {
        line.cursorColumn = m_cursor.column();
    }

    const int localStart = std::max(
        line.lineStartOffset,
        selectionStart);
    const int localEnd = std::min(
        lineEnd,
        selectionEnd);
    if (localEnd > localStart) {
        line.selectionStart =
            localStart - line.lineStartOffset;
        line.selectionEnd =
            localEnd - line.lineStartOffset;
    }
    const bool hasLineBreak =
        lineEnd < m_document.length();
    line.selectionIncludesNewline =
        hasLineBreak
        && selectionStart <= lineEnd
        && selectionEnd > lineEnd;
    return line;
}

QVariantList EditorLineWindowModel::buildSearchRanges(
    int lineStart,
    int lineEnd) const
{
    const QVector<TextDecoration> matches =
        m_decorations.decorationsInRange(
            DecorationSource::Search,
            lineStart,
            lineEnd,
            m_document.revision());
    QVariantList ranges;
    ranges.reserve(matches.size());
    for (const TextDecoration& match : matches) {
        const int start = std::max(
            0, match.offset - lineStart);
        const int end = std::min(
            lineEnd - lineStart,
            match.offset + match.length - lineStart);
        if (end <= start) {
            continue;
        }
        QVariantMap range;
        range.insert(QStringLiteral("start"), start);
        range.insert(QStringLiteral("end"), end);
        ranges.append(range);
    }
    return ranges;
}

void EditorLineWindowModel::scheduleRefresh()
{
    if (m_refreshPending) {
        return;
    }
    m_refreshPending = true;
    QTimer::singleShot(
        0,
        this,
        [this]() {
            m_refreshPending = false;
            refresh();
        });
}

bool EditorLineWindowModel::ensureCursorLineVisible()
{
    const int line = std::max(
        0,
        std::min(
            std::max(1, m_document.lineCount()) - 1,
            m_cursor.line()));
    const qreal lineTop =
        static_cast<qreal>(line) * m_lineHeight;
    const qreal lineBottom = lineTop + m_lineHeight;
    qreal nextScrollY = m_scrollY;
    if (lineTop < m_scrollY) {
        nextScrollY = lineTop;
    } else if (lineBottom
               > m_scrollY + m_viewportHeight) {
        nextScrollY =
            lineBottom - m_viewportHeight;
    }
    return setScrollY(nextScrollY);
}

bool EditorLineWindowModel::setScrollY(qreal scrollY)
{
    const qreal next = std::max<qreal>(
        0.0,
        std::min(maximumScrollY(), scrollY));
    if (qFuzzyCompare(m_scrollY + 1.0, next + 1.0)) {
        return false;
    }
    m_scrollY = next;
    emit viewportChanged();
    return true;
}

qreal EditorLineWindowModel::maximumScrollY() const
{
    return std::max<qreal>(
        0.0,
        static_cast<qreal>(
            std::max(1, m_document.lineCount()))
            * m_lineHeight
            - m_viewportHeight);
}

qreal EditorLineWindowModel::clampUnit(qreal value)
{
    return std::max<qreal>(
        0.0,
        std::min<qreal>(1.0, value));
}
