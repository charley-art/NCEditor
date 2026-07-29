#include "presentation/EditorLineWindowModel.h"

#include "cursor/EditorCursor.h"
#include "decorations/TextDecoration.h"
#include "decorations/TextDecorationStore.h"
#include "document/DocumentModel.h"
#include "layout/EditorViewLayout.h"

#include <algorithm>
#include <cmath>

namespace {

QString escapedRichText(const QString& text)
{
    return text.toHtmlEscaped();
}

}

EditorLineWindowModel::EditorLineWindowModel(
    const DocumentModel& document,
    const EditorCursor& cursor,
    const EditorViewLayout& layout,
    const TextDecorationStore& decorations,
    QObject* parent)
    : QAbstractListModel(parent)
    , m_document(document)
    , m_cursor(cursor)
    , m_layout(layout)
    , m_decorations(decorations)
{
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
    case DisplayTextRole:
        return line.displayText;
    case RichTextEnabledRole:
        return line.richTextEnabled;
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
    roles.insert(DisplayTextRole, "displayText");
    roles.insert(RichTextEnabledRole, "richTextEnabled");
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
    return m_layout.lineHeight();
}

void EditorLineWindowModel::refresh()
{
    const int totalLines = std::max(1, m_document.lineCount());
    const qreal safeLineHeight =
        std::max<qreal>(1.0, m_layout.lineHeight());
    const int visibleLines = std::max(
        1,
        static_cast<int>(std::ceil(
            m_layout.viewportSize().height()
            / safeLineHeight)) + 1);
    const int desiredRows = std::min(
        totalLines,
        visibleLines * 2 + 2);
    const int firstVisible = std::max(
        0,
        std::min(totalLines - 1,
                 m_layout.firstVisibleLine()));
    const int maximumStart =
        std::max(0, totalLines - desiredRows);
    const int windowStart = std::max(
        0,
        std::min(maximumStart,
                 firstVisible
                     - visibleLines / 2));
    const qreal nextContentY = std::max<qreal>(
        0.0,
        m_layout.scrollY()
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
    m_contentY = nextContentY;
    if (windowChangedValue || countChanged) {
        emit windowChanged();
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
    line.displayText = hasSearchDecorations
        ? buildDisplayText(
              line.lineStartOffset,
              line.plainText,
              &line.richTextEnabled)
        : line.plainText;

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
    line.selectionIncludesNewline =
        documentLine + 1 < m_document.lineCount()
        && selectionStart <= lineEnd
        && selectionEnd > lineEnd;
    return line;
}

QString EditorLineWindowModel::buildDisplayText(
    int lineStart,
    const QString& text,
    bool* richTextEnabled) const
{
    if (richTextEnabled) {
        *richTextEnabled = false;
    }
    const int lineEnd = lineStart + text.length();
    const QVector<TextDecoration> matches =
        m_decorations.decorationsInRange(
            DecorationSource::Search,
            lineStart,
            lineEnd,
            m_document.revision());
    if (matches.isEmpty()) {
        return text;
    }

    QString html = QStringLiteral(
        "<pre style=\"margin:0; color:#FFFFFF; "
        "font-family:'Open Sans'; font-size:18px;\">");
    int column = 0;
    for (const TextDecoration& match : matches) {
        const int start = std::max(
            0, match.offset - lineStart);
        const int end = std::min(
            text.length(),
            match.offset + match.length - lineStart);
        if (end <= start || end <= column) {
            continue;
        }
        const int effectiveStart =
            std::max(column, start);
        if (effectiveStart > column) {
            html += escapedRichText(
                text.mid(
                    column,
                    effectiveStart - column));
        }
        html += QStringLiteral(
            "<span style=\"background-color:#457ECE; "
            "color:#FFFFFF;\">");
        html += escapedRichText(
            text.mid(
                effectiveStart,
                end - effectiveStart));
        html += QStringLiteral("</span>");
        column = end;
    }
    if (column < text.length()) {
        html += escapedRichText(text.mid(column));
    }
    html += QStringLiteral("</pre>");
    if (richTextEnabled) {
        *richTextEnabled = true;
    }
    return html;
}
