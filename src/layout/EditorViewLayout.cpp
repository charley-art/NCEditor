#include "layout/EditorViewLayout.h"

#include "document/TextDocumentReader.h"

#include <QFontInfo>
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
        line.setLineWidth(std::numeric_limits<qreal>::max() / 4.0);
    }
    layout.endLayout();
    return line;
}

qreal preparedLineAdvance(const PreparedLine& line, int column)
{
    column = std::max(0, std::min(column, line.lineLength));
    if (line.fixedAdvance || !line.textLayout) {
        return column;
    }
    const QTextLine textLine = line.textLayout->lineAt(0);
    if (!textLine.isValid()) {
        return column;
    }
    const int localColumn = std::max(
        0, std::min(column - line.layoutFirstColumn,
                    line.textLayout->text().length()));
    return textLine.cursorToX(localColumn);
}

qreal viewXForColumn(const PreparedLine& line,
                     int column,
                     qreal charWidth)
{
    if (line.fixedAdvance || !line.textLayout) {
        return line.fullTextPosition.x()
            + (column - line.layoutFirstColumn) * charWidth;
    }
    return line.fullTextPosition.x()
        + preparedLineAdvance(line, column);
}

int preparedLineColumnAtX(const PreparedLine& line,
                          qreal viewX,
                          qreal charWidth)
{
    if (line.fixedAdvance || !line.textLayout) {
        const qreal localX = viewX - line.fullTextPosition.x();
        return std::max(0, std::min(
            line.lineLength,
            line.layoutFirstColumn
                + static_cast<int>(std::round(localX / charWidth))));
    }
    const QTextLine textLine = line.textLayout->lineAt(0);
    if (!textLine.isValid()) {
        return line.layoutFirstColumn;
    }
    const int localColumn = textLine.xToCursor(
        viewX - line.fullTextPosition.x(),
        QTextLine::CursorBetweenCharacters);
    return std::max(0, std::min(
        line.lineLength, line.layoutFirstColumn + localColumn));
}

}

TextLayoutOptions::TextLayoutOptions()
    : font(QStringLiteral("Open Sans"))
{
    font.setStyleHint(QFont::SansSerif);
    font.setPixelSize(18);
    font.setWeight(QFont::Normal);
    font.setStyle(QFont::StyleNormal);
    font.setLetterSpacing(QFont::AbsoluteSpacing, 0.0);
}

struct EditorViewLayout::CachedLine {
    int lineNumber = 0;
    int lineStartOffset = 0;
    int lineLength = 0;
    bool hasLineBreak = false;
    bool fixedAdvance = true;
    QString text;
    qreal width = 0.0;
    std::shared_ptr<QTextLayout> textLayout;
};

const PreparedLine* EditorLayoutSnapshot::lineAt(int lineNumber) const
{
    if (lineNumber < firstVisibleLine || lineNumber > lastVisibleLine) {
        return nullptr;
    }
    const int index = lineNumber - firstVisibleLine;
    if (index < 0 || index >= lines.size()
        || lines.at(index).lineNumber != lineNumber) {
        for (const PreparedLine& line : lines) {
            if (line.lineNumber == lineNumber) {
                return &line;
            }
        }
        return nullptr;
    }
    return &lines.at(index);
}

const PreparedLine* EditorLayoutSnapshot::lineForOffset(int offset) const
{
    offset = std::max(0, std::min(offset, documentLength));
    for (const PreparedLine& line : lines) {
        const int lineEnd = line.lineStartOffset + line.lineLength;
        if (offset >= line.lineStartOffset
            && offset <= lineEnd) {
            return &line;
        }
    }
    return nullptr;
}

QRectF EditorLayoutSnapshot::cursorRect(int offset) const
{
    const PreparedLine* line = lineForOffset(offset);
    if (!line) {
        return QRectF();
    }
    const int column = std::max(
        0, std::min(offset - line->lineStartOffset,
                    line->lineLength));
    return QRectF(
        viewXForColumn(*line, column, charWidth),
        line->numberRect.y() + 2.0,
        1.5,
        lineHeight - 4.0);
}

QRectF EditorLayoutSnapshot::preeditCursorRect(int offset) const
{
    QRectF rect = cursorRect(offset);
    if (!preedit.text.isEmpty()) {
        rect.translate(preedit.cursorAdvance, 0.0);
    }
    return rect;
}

QVector<QRectF> EditorLayoutSnapshot::rectsForRange(
    const SelectionRange& selection) const
{
    QVector<QRectF> rects;
    const int startOffset = std::max(
        0, std::min(selection.start(), documentLength));
    const int endOffset = std::max(
        0, std::min(selection.end(), documentLength));
    if (endOffset <= startOffset || lines.isEmpty()) {
        return rects;
    }

    const qreal textRight = viewportSize.width();
    for (const PreparedLine& line : lines) {
        const int lineStart = line.lineStartOffset;
        const int lineEnd = lineStart + line.lineLength;
        const int intersectionStart = std::max(startOffset, lineStart);
        const int intersectionEnd = std::min(endOffset, lineEnd);
        const bool includesLineBreak =
            line.hasLineBreak
            && startOffset <= lineEnd
            && endOffset > lineEnd;
        if (intersectionEnd <= intersectionStart
            && !includesLineBreak) {
            continue;
        }

        const int startColumn = intersectionStart - lineStart;
        const int endColumn = intersectionEnd - lineStart;
        qreal startX = viewXForColumn(line, startColumn, charWidth);
        qreal endX = viewXForColumn(line, endColumn, charWidth);
        if (includesLineBreak) {
            endX = std::max(
                endX,
                viewXForColumn(line, line.lineLength, charWidth)
                    + charWidth);
        }
        const qreal left = std::max(gutterWidth, startX);
        const qreal right = std::min(textRight, endX);
        if (right > left) {
            rects.append(QRectF(
                left,
                line.numberRect.y(),
                right - left,
                lineHeight));
        }
    }
    return rects;
}

int EditorLayoutSnapshot::offsetAtViewPoint(const QPointF& point) const
{
    if (lines.isEmpty()) {
        return 0;
    }
    const int targetLine = std::max(
        firstVisibleLine,
        std::min(
            lastVisibleLine,
            static_cast<int>(
                std::floor((point.y() + scrollY) / lineHeight))));
    const PreparedLine* line = lineAt(targetLine);
    if (!line) {
        line = point.y() < lines.first().numberRect.y()
            ? &lines.first()
            : &lines.last();
    }
    const int column = preparedLineColumnAtX(
        *line, point.x(), charWidth);
    return std::max(
        0,
        std::min(documentLength,
                 line->lineStartOffset + column));
}

EditorViewLayout::EditorViewLayout(
    const TextDocumentReader& document,
    const TextLayoutOptions& options)
    : m_document(document)
    , m_options(options)
    , m_font(options.font)
{
    m_fixedPitch = QFontInfo(m_font).fixedPitch();
    const QFontMetricsF metrics(m_font);
    m_charWidth = std::max<qreal>(
        1.0, metrics.horizontalAdvance(QLatin1Char('M')));
    m_lineHeight = std::max<qreal>(
        m_options.minimumLineHeight,
        std::ceil(metrics.height()) + m_options.verticalPadding);
}

QFont EditorViewLayout::editorFont() const { return m_font; }
int EditorViewLayout::fontPixelSize() const { return m_font.pixelSize(); }
qreal EditorViewLayout::lineHeight() const { return m_lineHeight; }
qreal EditorViewLayout::charWidth() const { return m_charWidth; }
QSizeF EditorViewLayout::viewportSize() const { return m_viewportSize; }
qreal EditorViewLayout::scrollX() const { return m_scrollX; }
qreal EditorViewLayout::scrollY() const { return m_scrollY; }
int EditorViewLayout::firstVisibleLine() const { return m_firstVisibleLine; }
int EditorViewLayout::lastVisibleLine() const { return m_lastVisibleLine; }

qreal EditorViewLayout::gutterWidth() const
{
    const int digits =
        QString::number(std::max(1, m_document.lineCount())).length();
    const QFontMetricsF metrics(m_font);
    const qreal numberWidth = metrics.horizontalAdvance(
        QString(digits, QLatin1Char('9')));
    return m_options.gutterLeftPadding
        + numberWidth
        + m_options.lineIndicatorSpacing
        + m_options.lineIndicatorBoxSize.width()
        + m_options.textLeftPadding;
}

std::shared_ptr<EditorViewLayout::CachedLine>
EditorViewLayout::cachedLine(int line) const
{
    line = std::max(
        0, std::min(line, std::max(0, m_document.lineCount() - 1)));
    const auto found = m_lineCache.constFind(line);
    if (found != m_lineCache.constEnd()) {
        touchCacheLine(line);
        return found.value();
    }

    std::shared_ptr<CachedLine> cached(new CachedLine);
    ++m_preparedLineCount;
    cached->lineNumber = line;
    cached->lineStartOffset = m_document.lineStartOffset(line);
    cached->lineLength = m_document.lineLength(line);
    cached->hasLineBreak =
        line + 1 < m_document.lineCount()
        && m_document.lineEndOffset(line) < m_document.length();
    if (cached->lineLength
        <= m_options.maximumShapedLineQChars) {
        cached->text = m_document.text(
            cached->lineStartOffset, cached->lineLength);
        cached->fixedAdvance =
            m_fixedPitch && isAsciiText(cached->text);
        if (cached->fixedAdvance) {
            cached->width = cached->lineLength * m_charWidth;
        } else {
            cached->textLayout.reset(
                new QTextLayout(cached->text, m_font));
            const QTextLine lineLayout =
                createTextLine(*cached->textLayout);
            cached->width = lineLayout.isValid()
                ? lineLayout.naturalTextWidth()
                : QFontMetricsF(m_font).horizontalAdvance(
                      cached->text);
        }
    } else {
        cached->fixedAdvance = m_fixedPitch;
        cached->width = cached->lineLength * m_charWidth;
    }

    m_lineCache.insert(line, cached);
    m_lineCacheLru.append(line);
    m_cachedQChars += std::max(1, cached->text.length());
    m_knownContentWidth = std::max(
        m_knownContentWidth,
        gutterWidth() + cached->width
            + m_options.horizontalTrailingSpace);
    trimLineCache();
    return cached;
}

void EditorViewLayout::touchCacheLine(int line) const
{
    m_lineCacheLru.removeAll(line);
    m_lineCacheLru.append(line);
}

void EditorViewLayout::trimLineCache() const
{
    while (!m_lineCacheLru.isEmpty()
           && (m_lineCache.size()
                   > m_options.maximumCachedLineCount
               || m_cachedQChars
                   > m_options.maximumCachedQChars)) {
        const int line = m_lineCacheLru.takeFirst();
        const auto found = m_lineCache.find(line);
        if (found == m_lineCache.end()) {
            continue;
        }
        m_cachedQChars -= std::max(1, found.value()->text.length());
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

qreal EditorViewLayout::advanceToColumn(
    const std::shared_ptr<CachedLine>& line,
    int column) const
{
    column = std::max(0, std::min(column, line->lineLength));
    if (line->fixedAdvance || !line->textLayout) {
        return column * m_charWidth;
    }
    const QTextLine textLine = line->textLayout->lineAt(0);
    return textLine.isValid()
        ? textLine.cursorToX(column)
        : QFontMetricsF(m_font).horizontalAdvance(
              line->text.left(column));
}

int EditorViewLayout::columnAtX(
    const std::shared_ptr<CachedLine>& line,
    qreal x) const
{
    if (line->lineLength <= 0 || x <= 0.0) {
        return 0;
    }
    if (line->fixedAdvance || !line->textLayout) {
        return std::max(0, std::min(
            line->lineLength,
            static_cast<int>(std::round(x / m_charWidth))));
    }
    const QTextLine textLine = line->textLayout->lineAt(0);
    return textLine.isValid()
        ? textLine.xToCursor(
              x, QTextLine::CursorBetweenCharacters)
        : std::max(0, std::min(
              line->lineLength,
              static_cast<int>(std::round(x / m_charWidth))));
}

PreparedInlineText EditorViewLayout::prepareInlineText(
    const QString& text, int cursorPosition) const
{
    PreparedInlineText prepared;
    prepared.text = text;
    prepared.fixedAdvance =
        m_fixedPitch && isAsciiText(text);
    cursorPosition = std::max(
        0, std::min(cursorPosition, text.length()));
    if (prepared.fixedAdvance) {
        prepared.width = text.length() * m_charWidth;
        prepared.cursorAdvance = cursorPosition * m_charWidth;
        return prepared;
    }

    prepared.textLayout.reset(new QTextLayout(text, m_font));
    const QTextLine line = createTextLine(*prepared.textLayout);
    if (line.isValid()) {
        prepared.width = line.naturalTextWidth();
        prepared.cursorAdvance = line.cursorToX(cursorPosition);
    } else {
        const QFontMetricsF metrics(m_font);
        prepared.width = metrics.horizontalAdvance(text);
        prepared.cursorAdvance =
            metrics.horizontalAdvance(text.left(cursorPosition));
    }
    return prepared;
}

EditorLayoutSnapshot EditorViewLayout::prepareLayout(
    const QString& preeditText,
    int preeditCursor) const
{
    EditorLayoutSnapshot snapshot;
    snapshot.documentRevision = m_document.revision();
    snapshot.documentLength = m_document.length();
    snapshot.firstVisibleLine = m_firstVisibleLine;
    snapshot.lastVisibleLine = m_lastVisibleLine;
    snapshot.lineHeight = m_lineHeight;
    snapshot.charWidth = m_charWidth;
    snapshot.gutterWidth = gutterWidth();
    snapshot.scrollX = m_scrollX;
    snapshot.scrollY = m_scrollY;
    snapshot.viewportSize = m_viewportSize;
    snapshot.font = m_font;
    snapshot.preedit =
        prepareInlineText(preeditText, preeditCursor);

    const QFontMetricsF metrics(m_font);
    snapshot.lines.reserve(std::max(
        0, m_lastVisibleLine - m_firstVisibleLine + 1));
    bool firstOffset = true;
    for (int lineNumber = m_firstVisibleLine;
         lineNumber <= m_lastVisibleLine;
         ++lineNumber) {
        const std::shared_ptr<CachedLine> source =
            cachedLine(lineNumber);
        PreparedLine line;
        line.lineNumber = lineNumber;
        line.lineStartOffset = source->lineStartOffset;
        line.lineLength = source->lineLength;
        line.hasLineBreak = source->hasLineBreak;
        line.fixedAdvance = source->fixedAdvance;
        line.text = source->text;
        line.width = source->width;
        line.textLayout = source->textLayout;
        line.layoutFirstColumn = 0;

        line.firstColumn = columnAtX(
            source,
            std::max<qreal>(
                0.0,
                m_scrollX
                    - m_options.horizontalOverscanColumns
                        * m_charWidth));
        const qreal textWidth = std::max<qreal>(
            0.0, m_viewportSize.width() - snapshot.gutterWidth);
        const int lastColumn = columnAtX(
            source,
            m_scrollX + textWidth
                + m_options.horizontalOverscanColumns
                    * m_charWidth);
        const int take = std::max(
            0, std::min(
                   source->lineLength - line.firstColumn,
                   std::max(
                       1, lastColumn - line.firstColumn + 1)));

        if (source->text.isEmpty() && source->lineLength > 0) {
            line.visibleText = m_document.text(
                source->lineStartOffset + line.firstColumn,
                take);
            line.fixedAdvance =
                m_fixedPitch
                && isAsciiText(line.visibleText);
            line.text = line.visibleText;
            line.layoutFirstColumn = line.firstColumn;
            if (!line.fixedAdvance) {
                line.textLayout.reset(
                    new QTextLayout(line.visibleText, m_font));
                const QTextLine shaped =
                    createTextLine(*line.textLayout);
                line.width = shaped.isValid()
                    ? shaped.naturalTextWidth()
                    : QFontMetricsF(m_font).horizontalAdvance(
                          line.visibleText);
            }
        } else {
            line.visibleText =
                source->text.mid(line.firstColumn, take);
        }

        const qreal y = lineNumber * m_lineHeight - m_scrollY;
        const qreal indicatorX =
            snapshot.gutterWidth
            - m_options.textLeftPadding
            - m_options.lineIndicatorBoxSize.width();
        const qreal indicatorY =
            y + (m_lineHeight
                    - m_options.lineIndicatorBoxSize.height())
                / 2.0;
        line.numberRect = QRectF(
            m_options.gutterLeftPadding,
            y,
            std::max<qreal>(
                0.0,
                indicatorX
                    - m_options.lineIndicatorSpacing
                    - m_options.gutterLeftPadding),
            m_lineHeight);
        line.lineIndicatorRect = QRectF(
            indicatorX,
            indicatorY,
            m_options.lineIndicatorBoxSize.width(),
            m_options.lineIndicatorBoxSize.height());
        const qreal verticalOffset =
            (m_lineHeight - metrics.height()) / 2.0;
        if (line.layoutFirstColumn == 0) {
            line.fullTextPosition = QPointF(
                snapshot.gutterWidth - m_scrollX,
                y + verticalOffset);
            line.textPosition = QPointF(
                snapshot.gutterWidth
                    + advanceToColumn(source, line.firstColumn)
                    - m_scrollX,
                y + verticalOffset);
        } else {
            line.textPosition = QPointF(
                snapshot.gutterWidth
                    + line.firstColumn * m_charWidth
                    - m_scrollX,
                y + verticalOffset);
            line.fullTextPosition = line.textPosition;
        }

        const int lineVisibleStart =
            line.lineStartOffset + line.firstColumn;
        const int lineVisibleEnd =
            lineVisibleStart + line.visibleText.length();
        if (firstOffset) {
            snapshot.visibleStartOffset = lineVisibleStart;
            snapshot.visibleEndOffset = lineVisibleEnd;
            firstOffset = false;
        } else {
            snapshot.visibleStartOffset = std::min(
                snapshot.visibleStartOffset, lineVisibleStart);
            snapshot.visibleEndOffset = std::max(
                snapshot.visibleEndOffset, lineVisibleEnd);
        }
        snapshot.lines.append(std::move(line));
    }
    if (firstOffset) {
        snapshot.visibleStartOffset = 0;
        snapshot.visibleEndOffset = 0;
    }
    return snapshot;
}

void EditorViewLayout::invalidate(const DocumentChange& change)
{
    const int lengthDelta =
        change.insertedLength - change.removedLength;
    const QList<int> keys = m_lineCache.keys();
    for (int line : keys) {
        const bool remove =
            change.lineStructureChanged
                ? line >= change.firstAffectedLine
                : line >= change.firstAffectedLine
                    && line <= change.lastAffectedLine;
        if (remove) {
            const auto found = m_lineCache.find(line);
            if (found != m_lineCache.end()) {
                m_cachedQChars -= std::max(
                    1, found.value()->text.length());
                m_lineCache.erase(found);
            }
            m_lineCacheLru.removeAll(line);
        } else if (!change.lineStructureChanged
                   && line > change.lastAffectedLine) {
            m_lineCache[line]->lineStartOffset += lengthDelta;
        }
    }
    if (change.lineStructureChanged) {
        m_knownContentWidth = 0.0;
    }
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

bool EditorViewLayout::setFontPixelSize(
    int pixelSize,
    int anchorOffset)
{
    pixelSize = std::max(12, std::min(32, pixelSize));
    if (m_font.pixelSize() == pixelSize) {
        return false;
    }

    const qreal visibleLine = m_lineHeight > 0.0
        ? m_scrollY / m_lineHeight
        : 0.0;
    m_font.setPixelSize(pixelSize);
    m_options.font = m_font;
    m_fixedPitch = QFontInfo(m_font).fixedPitch();
    const QFontMetricsF metrics(m_font);
    m_charWidth = std::max<qreal>(
        1.0, metrics.horizontalAdvance(QLatin1Char('M')));
    m_lineHeight = std::max<qreal>(
        m_options.minimumLineHeight,
        std::ceil(metrics.height()) + m_options.verticalPadding);

    clearLineCache();
    m_scrollY = visibleLine * m_lineHeight;
    setScroll(m_scrollX, m_scrollY, anchorOffset);
    return true;
}

void EditorViewLayout::reset()
{
    m_scrollX = 0.0;
    m_scrollY = 0.0;
    clearLineCache();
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
    m_scrollX = std::max<qreal>(
        0.0, std::min(maximumScrollX(anchorOffset), x));
    m_scrollY = std::max<qreal>(
        0.0, std::min(maximumScrollY(), y));
    updateVisibleRange();
    m_scrollX = std::min(m_scrollX, maximumScrollX(anchorOffset));
    return oldX != m_scrollX || oldY != m_scrollY;
}

bool EditorViewLayout::ensureOffsetVisible(int offset)
{
    offset = std::max(0, std::min(offset, m_document.length()));
    const QRectF cursor = cursorRectForOffset(offset);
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
        nextX += cursor.right() - m_viewportSize.width()
            + m_options.horizontalTrailingSpace;
    }
    return setScroll(nextX, nextY, offset);
}

void EditorViewLayout::updateVisibleRange()
{
    const int oldFirstLine = m_firstVisibleLine;
    const int oldLastLine = m_lastVisibleLine;
    const int count = std::max(1, m_document.lineCount());
    m_firstVisibleLine = std::max(0, std::min(
        count - 1,
        static_cast<int>(std::floor(m_scrollY / m_lineHeight))));
    const int visibleCount = static_cast<int>(
        std::ceil(m_viewportSize.height() / m_lineHeight)) + 1;
    m_lastVisibleLine = std::max(
        m_firstVisibleLine,
        std::min(count - 1, m_firstVisibleLine + visibleCount));
    if (oldFirstLine != m_firstVisibleLine
        || oldLastLine != m_lastVisibleLine) {
        m_knownContentWidth = 0.0;
    }
}

qreal EditorViewLayout::verticalPosition() const
{
    const qreal maximum = maximumScrollY();
    return maximum <= 0.0 ? 0.0 : clampUnit(m_scrollY / maximum);
}

qreal EditorViewLayout::verticalSize() const
{
    const qreal height = std::max<qreal>(
        1.0, m_document.lineCount() * m_lineHeight);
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
    return setScroll(
        m_scrollX, clampUnit(position) * maximumScrollY(), anchorOffset);
}

bool EditorViewLayout::setHorizontalPosition(qreal position, int anchorOffset)
{
    return setScroll(
        clampUnit(position) * maximumScrollX(anchorOffset),
        m_scrollY,
        anchorOffset);
}

qreal EditorViewLayout::lineToY(int line) const
{
    return line * m_lineHeight - m_scrollY;
}

QRectF EditorViewLayout::cursorRectForOffset(int offset) const
{
    const int line = m_document.lineFromOffset(offset);
    return QRectF(
        xForOffset(offset),
        lineToY(line) + 2.0,
        1.5,
        m_lineHeight - 4.0);
}

qreal EditorViewLayout::contentWidth(int anchorOffset) const
{
    if (m_document.lineCount() <= 0) {
        return m_viewportSize.width();
    }
    qreal longest = std::max<qreal>(
        0.0,
        m_knownContentWidth - gutterWidth()
            - m_options.horizontalTrailingSpace);
    for (int line = m_firstVisibleLine;
         line <= m_lastVisibleLine;
         ++line) {
        longest = std::max(longest, lineWidth(line));
    }
    anchorOffset = std::max(
        0, std::min(anchorOffset, m_document.length()));
    longest = std::max(
        longest,
        lineWidth(m_document.lineFromOffset(anchorOffset)));
    const qreal width = std::max(
        m_viewportSize.width(),
        gutterWidth() + longest
            + m_options.horizontalTrailingSpace);
    m_knownContentWidth = std::max(m_knownContentWidth, width);
    return m_knownContentWidth;
}

qreal EditorViewLayout::xForOffset(int offset) const
{
    offset = std::max(0, std::min(offset, m_document.length()));
    const int line = m_document.lineFromOffset(offset);
    const int column = offset - m_document.lineStartOffset(line);
    return gutterWidth()
        + lineAdvanceToColumn(line, column)
        - m_scrollX;
}

qreal EditorViewLayout::maximumScrollY() const
{
    return std::max<qreal>(
        0.0,
        m_document.lineCount() * m_lineHeight
            - m_viewportSize.height());
}

qreal EditorViewLayout::maximumScrollX(int anchorOffset) const
{
    return std::max<qreal>(
        0.0, contentWidth(anchorOffset) - m_viewportSize.width());
}

qreal EditorViewLayout::clampUnit(qreal value)
{
    return std::max<qreal>(
        0.0, std::min<qreal>(1.0, value));
}

qreal EditorViewLayout::lineAdvanceToColumn(
    int line, int column) const
{
    return advanceToColumn(cachedLine(line), column);
}

qreal EditorViewLayout::lineWidth(int line) const
{
    return cachedLine(line)->width;
}

bool EditorViewLayout::isAsciiText(const QString& text)
{
    for (int index = 0; index < text.length(); ++index) {
        const ushort value = text.at(index).unicode();
        if (value >= 0x80 || value == '\t') {
            return false;
        }
    }
    return true;
}
