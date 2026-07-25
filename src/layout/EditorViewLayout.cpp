#include "layout/EditorViewLayout.h"

#include "document/TextDocumentReader.h"

#include <QFontMetricsF>

#include <algorithm>
#include <cmath>

EditorViewLayout::EditorViewLayout(const TextDocumentReader& document)
    : m_document(document)
    , m_font(QStringLiteral("Consolas"))
{
    m_font.setStyleHint(QFont::Monospace);
    m_font.setPointSize(10);
    m_charWidth = std::max<qreal>(
        1.0, QFontMetricsF(m_font).horizontalAdvance(QLatin1Char('M')));
}

QFont EditorViewLayout::editorFont() const { return m_font; }
qreal EditorViewLayout::lineHeight() const { return m_lineHeight; }
qreal EditorViewLayout::charWidth() const { return m_charWidth; }
QSizeF EditorViewLayout::viewportSize() const { return m_viewportSize; }
qreal EditorViewLayout::scrollX() const { return m_scrollX; }
qreal EditorViewLayout::scrollY() const { return m_scrollY; }
int EditorViewLayout::firstVisibleLine() const { return m_firstVisibleLine; }
int EditorViewLayout::lastVisibleLine() const { return m_lastVisibleLine; }

qreal EditorViewLayout::gutterWidth() const
{
    const int digits = QString::number(std::max(1, m_document.lineCount())).length();
    return 30.0 + digits * m_charWidth;
}

VisibleTextRange EditorViewLayout::visibleTextRange() const
{
    VisibleTextRange range;
    range.firstLine = m_firstVisibleLine;
    range.lastLine = m_lastVisibleLine;
    const qreal width = std::max<qreal>(0.0, m_viewportSize.width() - gutterWidth());
    range.firstColumn = std::max(0, static_cast<int>(std::floor(m_scrollX / m_charWidth)));
    range.columnCount = width <= 0.0
        ? 0
        : std::max(1, static_cast<int>(std::ceil(width / m_charWidth)) + 2);
    return range;
}

bool EditorViewLayout::setViewportSize(const QSizeF& size, int anchorOffset)
{
    if (m_viewportSize == size) {
        return false;
    }
    m_viewportSize = size;
    setScroll(m_scrollX, m_scrollY, anchorOffset);
    updateVisibleRange();
    return true;
}

void EditorViewLayout::reset()
{
    m_scrollX = 0.0;
    m_scrollY = 0.0;
    updateVisibleRange();
}

bool EditorViewLayout::scrollBy(qreal dx, qreal dy, int anchorOffset)
{
    return setScroll(m_scrollX + dx, m_scrollY + dy, anchorOffset);
}

bool EditorViewLayout::setScroll(qreal x, qreal y, int anchorOffset)
{
    const qreal oldX = m_scrollX;
    const qreal oldY = m_scrollY;
    m_scrollX = std::max<qreal>(0.0, std::min(maximumScrollX(anchorOffset), x));
    m_scrollY = std::max<qreal>(0.0, std::min(maximumScrollY(), y));
    updateVisibleRange();
    m_scrollX = std::min(m_scrollX, maximumScrollX(anchorOffset));
    return oldX != m_scrollX || oldY != m_scrollY;
}

bool EditorViewLayout::ensureOffsetVisible(int offset)
{
    offset = std::max(0, std::min(offset, m_document.length()));
    const QRectF cursor = cursorRect(offset);
    qreal nextX = m_scrollX;
    qreal nextY = m_scrollY;
    if (cursor.y() < 0.0) {
        nextY += cursor.y();
    } else if (cursor.bottom() > m_viewportSize.height()) {
        nextY += cursor.bottom() - m_viewportSize.height();
    }
    const qreal gutter = gutterWidth();
    if (cursor.x() < gutter) {
        nextX = std::max<qreal>(0.0, nextX + cursor.x() - gutter);
    } else if (cursor.right() > m_viewportSize.width()) {
        nextX += cursor.right() - m_viewportSize.width() + 24.0;
    }
    return setScroll(nextX, nextY, offset);
}

void EditorViewLayout::updateVisibleRange()
{
    const int count = std::max(1, m_document.lineCount());
    m_firstVisibleLine = std::max(0, std::min(
        count - 1, static_cast<int>(std::floor(m_scrollY / m_lineHeight))));
    const int visibleCount = static_cast<int>(
        std::ceil(m_viewportSize.height() / m_lineHeight)) + 1;
    m_lastVisibleLine = std::max(m_firstVisibleLine,
        std::min(count - 1, m_firstVisibleLine + visibleCount));
}

qreal EditorViewLayout::verticalPosition() const
{
    const qreal maximum = maximumScrollY();
    return maximum <= 0.0 ? 0.0 : clampUnit(m_scrollY / maximum);
}

qreal EditorViewLayout::verticalSize() const
{
    const qreal height = std::max<qreal>(1.0, m_document.lineCount() * m_lineHeight);
    return clampUnit(m_viewportSize.height() / height);
}

qreal EditorViewLayout::horizontalPosition(int anchorOffset) const
{
    const qreal maximum = maximumScrollX(anchorOffset);
    return maximum <= 0.0 ? 0.0 : clampUnit(m_scrollX / maximum);
}

qreal EditorViewLayout::horizontalSize(int anchorOffset) const
{
    return clampUnit(m_viewportSize.width()
                     / std::max<qreal>(1.0, contentWidth(anchorOffset)));
}

bool EditorViewLayout::setVerticalPosition(qreal position, int anchorOffset)
{
    return setScroll(m_scrollX, clampUnit(position) * maximumScrollY(), anchorOffset);
}

bool EditorViewLayout::setHorizontalPosition(qreal position, int anchorOffset)
{
    return setScroll(clampUnit(position) * maximumScrollX(anchorOffset),
                     m_scrollY,
                     anchorOffset);
}

qreal EditorViewLayout::lineToY(int line) const
{
    return line * m_lineHeight - m_scrollY;
}

int EditorViewLayout::yToLine(qreal y) const
{
    const int line = static_cast<int>(std::floor((y + m_scrollY) / m_lineHeight));
    return std::max(0, std::min(line, std::max(0, m_document.lineCount() - 1)));
}

QRectF EditorViewLayout::cursorRect(int offset) const
{
    const int line = m_document.lineFromOffset(offset);
    const int column = m_document.columnFromOffset(offset);
    return QRectF(gutterWidth() + column * m_charWidth - m_scrollX,
                  lineToY(line) + 2.0,
                  1.5,
                  m_lineHeight - 4.0);
}

int EditorViewLayout::positionAt(const QPointF& point) const
{
    const int line = yToLine(point.y());
    const qreal textX = point.x() - gutterWidth() + m_scrollX;
    const int column = std::max(0, static_cast<int>(std::round(textX / m_charWidth)));
    return m_document.offsetFromLineColumn(line, column);
}

QVector<QRectF> EditorViewLayout::selectionRects(const SelectionRange& selection) const
{
    QVector<QRectF> rects;
    const int startOffset = std::max(0, std::min(selection.start(), m_document.length()));
    const int endOffset = std::max(0, std::min(selection.end(), m_document.length()));
    if (endOffset <= startOffset) {
        return rects;
    }

    const int selectionFirstLine = m_document.lineFromOffset(startOffset);
    const int selectionLastLine = m_document.lineFromOffset(endOffset - 1);
    const int firstLine = std::max(selectionFirstLine, m_firstVisibleLine);
    const int lastLine = std::min(selectionLastLine, m_lastVisibleLine);
    const qreal gutter = gutterWidth();
    const qreal textWidth = std::max<qreal>(0.0, m_viewportSize.width() - gutter);
    if (firstLine > lastLine || textWidth <= 0.0) {
        return rects;
    }

    const int firstColumn = std::max(0, static_cast<int>(std::floor(m_scrollX / m_charWidth)));
    const int lastColumn = firstColumn
        + std::max(1, static_cast<int>(std::ceil(textWidth / m_charWidth)) + 1);
    rects.reserve(lastLine - firstLine + 1);
    for (int line = firstLine; line <= lastLine; ++line) {
        const int lineStart = m_document.lineStartOffset(line);
        const int lineEnd = m_document.lineEndOffset(line);
        const int intersectionStart = std::max(startOffset, lineStart);
        const int intersectionEnd = std::min(endOffset, lineEnd);
        int startColumn = intersectionStart - lineStart;
        int endColumn = intersectionEnd - lineStart;

        const bool includesLineBreak = line + 1 < m_document.lineCount()
            && startOffset <= lineEnd
            && endOffset > lineEnd;
        if (intersectionEnd <= intersectionStart && !includesLineBreak) {
            continue;
        }
        if (includesLineBreak) {
            startColumn = std::min(startColumn, m_document.lineLength(line));
            endColumn = std::max(endColumn, m_document.lineLength(line) + 1);
        }

        const int visibleStart = std::max(startColumn, firstColumn);
        const int visibleEnd = std::min(endColumn, lastColumn);
        if (visibleEnd <= visibleStart) {
            continue;
        }
        const qreal x = gutter + visibleStart * m_charWidth - m_scrollX;
        const qreal right = std::min<qreal>(
            m_viewportSize.width(), x + (visibleEnd - visibleStart) * m_charWidth);
        const qreal left = std::max<qreal>(gutter, x);
        if (right > left) {
            rects.append(QRectF(left, lineToY(line), right - left, m_lineHeight));
        }
    }
    return rects;
}

qreal EditorViewLayout::contentWidth(int anchorOffset) const
{
    const int count = m_document.lineCount();
    if (count <= 0) {
        return m_viewportSize.width();
    }
    int longest = 0;
    for (int line = m_firstVisibleLine; line <= m_lastVisibleLine; ++line) {
        longest = std::max(longest, m_document.lineLength(line));
    }
    anchorOffset = std::max(0, std::min(anchorOffset, m_document.length()));
    longest = std::max(longest,
                       m_document.lineLength(m_document.lineFromOffset(anchorOffset)));
    return std::max(m_viewportSize.width(), gutterWidth() + longest * m_charWidth + 24.0);
}

qreal EditorViewLayout::maximumScrollY() const
{
    return std::max<qreal>(
        0.0, m_document.lineCount() * m_lineHeight - m_viewportSize.height());
}

qreal EditorViewLayout::maximumScrollX(int anchorOffset) const
{
    return std::max<qreal>(0.0, contentWidth(anchorOffset) - m_viewportSize.width());
}

qreal EditorViewLayout::clampUnit(qreal value)
{
    return std::max<qreal>(0.0, std::min<qreal>(1.0, value));
}
