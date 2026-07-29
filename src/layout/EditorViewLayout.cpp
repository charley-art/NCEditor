#include "layout/EditorViewLayout.h"

#include "document/TextDocumentReader.h"

#include <QFontMetricsF>
#include <QTextLayout>
#include <QTextOption>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

QTextLine createTextLine(QTextLayout& layout)
{
    QTextOption option;
    option.setWrapMode(QTextOption::NoWrap);
    layout.setTextOption(option);
    layout.beginLayout();
    QTextLine line = layout.createLine();
    if (line.isValid()) {
        line.setLineWidth(
            std::numeric_limits<qreal>::max() / 4.0);
    }
    layout.endLayout();
    return line;
}

}

TextLayoutOptions::TextLayoutOptions()
    : font(QStringLiteral("Open Sans"))
{
    font.setStyleHint(QFont::SansSerif);
    font.setPixelSize(18);
    font.setWeight(QFont::Normal);
    font.setStyle(QFont::StyleNormal);
    font.setLetterSpacing(
        QFont::AbsoluteSpacing, 0.0);
}

struct EditorViewLayout::CachedLine {
    int length = 0;
    QString text;
    qreal width = 0.0;
    std::shared_ptr<QTextLayout> textLayout;
};

EditorViewLayout::EditorViewLayout(
    const TextDocumentReader& document,
    const TextLayoutOptions& options)
    : m_document(document)
    , m_options(options)
    , m_font(options.font)
{
    const QFontMetricsF metrics(m_font);
    m_charWidth = std::max<qreal>(
        1.0,
        metrics.horizontalAdvance(QLatin1Char('M')));
    m_lineHeight = std::max<qreal>(
        m_options.minimumLineHeight,
        std::ceil(metrics.height()));
    updateVisibleRange();
}

qreal EditorViewLayout::lineHeight() const
{
    return m_lineHeight;
}

QSizeF EditorViewLayout::viewportSize() const
{
    return m_viewportSize;
}

qreal EditorViewLayout::scrollX() const
{
    return m_scrollX;
}

qreal EditorViewLayout::scrollY() const
{
    return m_scrollY;
}

int EditorViewLayout::firstVisibleLine() const
{
    return m_firstVisibleLine;
}

int EditorViewLayout::lastVisibleLine() const
{
    return m_lastVisibleLine;
}

bool EditorViewLayout::setViewportSize(
    const QSizeF& size,
    int anchorOffset)
{
    if (m_viewportSize == size) {
        return false;
    }
    m_viewportSize = QSizeF(
        std::max<qreal>(0.0, size.width()),
        std::max<qreal>(0.0, size.height()));
    setScroll(m_scrollX, m_scrollY, anchorOffset);
    updateVisibleRange();
    return true;
}

void EditorViewLayout::reset()
{
    m_scrollX = 0.0;
    m_scrollY = 0.0;
    clearLineCache();
    updateVisibleRange();
}

bool EditorViewLayout::scrollBy(
    qreal dx,
    qreal dy,
    int anchorOffset)
{
    return setScroll(
        m_scrollX + dx,
        m_scrollY + dy,
        anchorOffset);
}

bool EditorViewLayout::setScroll(
    qreal x,
    qreal y,
    int anchorOffset)
{
    const qreal oldX = m_scrollX;
    const qreal oldY = m_scrollY;
    m_scrollY = std::max<qreal>(
        0.0,
        std::min(maximumScrollY(), y));
    updateVisibleRange();
    m_scrollX = std::max<qreal>(
        0.0,
        std::min(maximumScrollX(anchorOffset), x));
    return oldX != m_scrollX
        || oldY != m_scrollY;
}

bool EditorViewLayout::ensureOffsetVisible(int offset)
{
    offset = std::max(
        0,
        std::min(offset, m_document.length()));
    const int line =
        m_document.lineFromOffset(offset);
    const int column =
        offset - m_document.lineStartOffset(line);
    const qreal cursorX =
        m_options.gutterWidth
        + lineAdvanceToColumn(line, column)
        - m_scrollX;
    const qreal cursorY =
        line * m_lineHeight - m_scrollY;

    qreal nextX = m_scrollX;
    qreal nextY = m_scrollY;
    if (cursorY < 0.0) {
        nextY += cursorY;
    } else if (cursorY + m_lineHeight
               > m_viewportSize.height()) {
        nextY += cursorY + m_lineHeight
            - m_viewportSize.height();
    }
    if (cursorX < m_options.gutterWidth) {
        nextX = std::max<qreal>(
            0.0,
            nextX + cursorX
                - m_options.gutterWidth);
    } else if (cursorX > m_viewportSize.width()) {
        nextX += cursorX
            - m_viewportSize.width()
            + m_options.horizontalTrailingSpace;
    }
    return setScroll(nextX, nextY, offset);
}

void EditorViewLayout::updateVisibleRange()
{
    const int oldFirst = m_firstVisibleLine;
    const int oldLast = m_lastVisibleLine;
    const int lineCount =
        std::max(1, m_document.lineCount());
    m_firstVisibleLine = std::max(
        0,
        std::min(
            lineCount - 1,
            static_cast<int>(
                std::floor(
                    m_scrollY / m_lineHeight))));
    const int visibleCount = std::max(
        1,
        static_cast<int>(
            std::ceil(
                m_viewportSize.height()
                / m_lineHeight)) + 1);
    m_lastVisibleLine = std::min(
        lineCount - 1,
        m_firstVisibleLine + visibleCount);
    if (oldFirst != m_firstVisibleLine
        || oldLast != m_lastVisibleLine) {
        m_knownContentWidth = 0.0;
    }
}

qreal EditorViewLayout::verticalPosition() const
{
    const qreal maximum = maximumScrollY();
    return maximum <= 0.0
        ? 0.0
        : clampUnit(m_scrollY / maximum);
}

qreal EditorViewLayout::verticalSize() const
{
    const qreal contentHeight =
        std::max<qreal>(
            1.0,
            m_document.lineCount()
                * m_lineHeight);
    return clampUnit(
        m_viewportSize.height()
        / contentHeight);
}

qreal EditorViewLayout::horizontalPosition(
    int anchorOffset) const
{
    const qreal maximum =
        maximumScrollX(anchorOffset);
    return maximum <= 0.0
        ? 0.0
        : clampUnit(m_scrollX / maximum);
}

qreal EditorViewLayout::horizontalSize(
    int anchorOffset) const
{
    return clampUnit(
        m_viewportSize.width()
        / std::max<qreal>(
            1.0,
            contentWidth(anchorOffset)));
}

bool EditorViewLayout::setVerticalPosition(
    qreal position,
    int anchorOffset)
{
    return setScroll(
        m_scrollX,
        clampUnit(position) * maximumScrollY(),
        anchorOffset);
}

bool EditorViewLayout::setHorizontalPosition(
    qreal position,
    int anchorOffset)
{
    return setScroll(
        clampUnit(position)
            * maximumScrollX(anchorOffset),
        m_scrollY,
        anchorOffset);
}

void EditorViewLayout::invalidate(
    const DocumentChange& change)
{
    if (change.lineStructureChanged) {
        clearLineCache();
        updateVisibleRange();
        return;
    }

    for (int line = change.firstAffectedLine;
         line <= change.lastAffectedLine;
         ++line) {
        const auto found = m_lineCache.find(line);
        if (found == m_lineCache.end()) {
            continue;
        }
        m_cachedQChars -= std::max(
            1, found.value()->text.length());
        m_lineCache.erase(found);
        m_lineCacheLru.removeAll(line);
    }
    m_knownContentWidth = 0.0;
}

std::shared_ptr<EditorViewLayout::CachedLine>
EditorViewLayout::cachedLine(int line) const
{
    line = std::max(
        0,
        std::min(
            line,
            std::max(
                0,
                m_document.lineCount() - 1)));
    const auto found =
        m_lineCache.constFind(line);
    if (found != m_lineCache.constEnd()) {
        touchCacheLine(line);
        return found.value();
    }

    std::shared_ptr<CachedLine> cached(
        new CachedLine);
    cached->length =
        m_document.lineLength(line);
    cached->text =
        m_document.text(
            m_document.lineStartOffset(line),
            cached->length);
    if (cached->length
        <= m_options.maximumShapedLineQChars) {
        cached->textLayout.reset(
            new QTextLayout(
                cached->text,
                m_font));
        const QTextLine textLine =
            createTextLine(*cached->textLayout);
        cached->width = textLine.isValid()
            ? textLine.naturalTextWidth()
            : QFontMetricsF(m_font)
                  .horizontalAdvance(cached->text);
    } else {
        cached->width =
            cached->length * m_charWidth;
    }

    m_lineCache.insert(line, cached);
    m_lineCacheLru.append(line);
    m_cachedQChars += std::max(
        1, cached->text.length());
    trimLineCache();
    return cached;
}

void EditorViewLayout::touchCacheLine(
    int line) const
{
    m_lineCacheLru.removeAll(line);
    m_lineCacheLru.append(line);
}

void EditorViewLayout::trimLineCache() const
{
    while (!m_lineCacheLru.isEmpty()
           && (m_lineCache.size()
                   > m_options
                         .maximumCachedLineCount
               || m_cachedQChars
                   > m_options
                         .maximumCachedQChars)) {
        const int line =
            m_lineCacheLru.takeFirst();
        const auto found =
            m_lineCache.find(line);
        if (found == m_lineCache.end()) {
            continue;
        }
        m_cachedQChars -= std::max(
            1, found.value()->text.length());
        m_lineCache.erase(found);
    }
}

void EditorViewLayout::clearLineCache()
{
    m_lineCache.clear();
    m_lineCacheLru.clear();
    m_cachedQChars = 0;
    m_knownContentWidth = 0.0;
}

qreal EditorViewLayout::lineAdvanceToColumn(
    int line,
    int column) const
{
    const std::shared_ptr<CachedLine> cached =
        cachedLine(line);
    column = std::max(
        0,
        std::min(column, cached->length));
    if (!cached->textLayout) {
        return column * m_charWidth;
    }
    const QTextLine textLine =
        cached->textLayout->lineAt(0);
    return textLine.isValid()
        ? textLine.cursorToX(column)
        : QFontMetricsF(m_font)
              .horizontalAdvance(
                  cached->text.left(column));
}

qreal EditorViewLayout::lineWidth(int line) const
{
    return cachedLine(line)->width;
}

qreal EditorViewLayout::contentWidth(
    int anchorOffset) const
{
    qreal longest = 0.0;
    for (int line = m_firstVisibleLine;
         line <= m_lastVisibleLine;
         ++line) {
        longest = std::max(
            longest,
            lineWidth(line));
    }
    anchorOffset = std::max(
        0,
        std::min(
            anchorOffset,
            m_document.length()));
    longest = std::max(
        longest,
        lineWidth(
            m_document.lineFromOffset(
                anchorOffset)));
    const qreal width = std::max(
        m_viewportSize.width(),
        m_options.gutterWidth
            + longest
            + m_options.horizontalTrailingSpace);
    m_knownContentWidth = std::max(
        m_knownContentWidth,
        width);
    return m_knownContentWidth;
}

qreal EditorViewLayout::maximumScrollY() const
{
    return std::max<qreal>(
        0.0,
        m_document.lineCount()
            * m_lineHeight
            - m_viewportSize.height());
}

qreal EditorViewLayout::maximumScrollX(
    int anchorOffset) const
{
    return std::max<qreal>(
        0.0,
        contentWidth(anchorOffset)
            - m_viewportSize.width());
}

qreal EditorViewLayout::clampUnit(
    qreal value)
{
    return std::max<qreal>(
        0.0,
        std::min<qreal>(1.0, value));
}
