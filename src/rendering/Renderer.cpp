#include "rendering/Renderer.h"
#include "rendering/RenderFrame.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QTextLayout>

#include <algorithm>

namespace {

QVector<QTextLayout::FormatRange> textFormats(
    const QVector<RenderFormatRange>& formats)
{
    QVector<QTextLayout::FormatRange> result;
    result.reserve(formats.size());
    for (const RenderFormatRange& source : formats) {
        if (source.length <= 0) {
            continue;
        }
        QTextLayout::FormatRange format;
        format.start = source.start;
        format.length = source.length;
        format.format.setForeground(source.color);
        result.append(format);
    }
    return result;
}

void drawPreparedLayout(QPainter& painter,
                    const std::shared_ptr<QTextLayout>& layout,
                    const QPointF& position,
                    const QVector<RenderFormatRange>& formats)
{
    if (!layout || layout->text().isEmpty()) {
        return;
    }
    layout->draw(&painter, position, textFormats(formats));
}

void drawAsciiLine(QPainter& painter,
                   const RenderLine& line,
                   const RenderFrame& frame,
                   qreal baseline)
{
    int textOffset = 0;
    const auto drawRange = [&](int start,
                               int length,
                               const QColor& color) {
        if (length <= 0) {
            return;
        }
        painter.setPen(color);
        painter.drawText(
            QPointF(
                line.textPosition.x()
                    + start * frame.charWidth,
                baseline),
            line.text.mid(start, length));
    };
    for (const RenderFormatRange& format : line.formats) {
        const int start = std::max(
            textOffset,
            std::min(format.start, line.text.length()));
        const int end = std::max(
            start,
            std::min(
                format.start + format.length,
                line.text.length()));
        drawRange(
            textOffset,
            start - textOffset,
            frame.theme.text);
        drawRange(start, end - start, format.color);
        textOffset = end;
    }
    drawRange(
        textOffset,
        line.text.length() - textOffset,
        frame.theme.text);
}

}

namespace {

void paintBackground(QPainter& painter, const RenderFrame& frame)
{
    painter.fillRect(frame.exposedRect, frame.theme.background);
}

void paintUnderlays(QPainter& painter, const RenderFrame& frame)
{
    painter.fillRect(frame.currentLineRect, frame.theme.currentLine);
    for (const RenderSearchRect& search : frame.searchRects) {
        painter.setPen(
            search.current
                ? frame.theme.currentSearchBorder
                : Qt::NoPen);
        painter.setBrush(
            search.current
                ? frame.theme.currentSearch
                : frame.theme.search);
        painter.drawRect(
            search.rect.adjusted(0.0, 2.0, 0.0, -2.0));
    }

    painter.setPen(Qt::NoPen);
    painter.setBrush(frame.theme.selection);
    for (const QRectF& rect : frame.selectionRects) {
        painter.drawRect(rect);
    }
}

void paintGutter(QPainter& painter, const RenderFrame& frame)
{
    painter.fillRect(
        frame.gutterRect, frame.theme.gutterBackground);
    painter.setPen(frame.theme.gutterText);
    for (const RenderLine& line : frame.lines) {
        painter.drawText(
            line.numberRect,
            Qt::AlignRight | Qt::AlignVCenter,
            QString::number(line.lineNumber));
    }
    painter.setPen(frame.theme.gutterDivider);
    painter.drawLine(
        QPointF(
            frame.gutterWidth - 0.5,
            frame.gutterRect.top()),
        QPointF(
            frame.gutterWidth - 0.5,
            frame.gutterRect.bottom()));
}

void paintTextLines(QPainter& painter, const RenderFrame& frame)
{
    painter.save();
    painter.setClipRect(frame.textClipRect);
    painter.setPen(frame.theme.text);
    const QFontMetricsF metrics(frame.font);
    for (const RenderLine& line : frame.lines) {
        if (line.ascii) {
            drawAsciiLine(
                painter,
                line,
                frame,
                line.textPosition.y() + metrics.ascent());
        } else {
            drawPreparedLayout(
                painter,
                line.textLayout,
                line.layoutPosition,
                line.formats);
        }
    }
    painter.restore();
}

void paintOverlays(QPainter& painter, const RenderFrame& frame)
{
    if (frame.preedit.text.isEmpty()) {
        return;
    }
    painter.save();
    painter.setClipRect(frame.textClipRect);
    painter.fillRect(
        frame.preedit.rect,
        frame.theme.preeditBackground);
    painter.setPen(frame.theme.text);
    const QFontMetricsF metrics(frame.font);
    if (frame.preedit.ascii) {
        painter.drawText(
            QPointF(
                frame.preedit.rect.x(),
                frame.preedit.rect.y()
                    + (frame.lineHeight - metrics.height()) / 2.0
                    + metrics.ascent()),
            frame.preedit.text);
    } else {
        drawPreparedLayout(
            painter,
            frame.preedit.textLayout,
            QPointF(
                frame.preedit.rect.x(),
                frame.preedit.rect.y()
                    + (frame.lineHeight - metrics.height()) / 2.0),
            QVector<RenderFormatRange>());
    }
    painter.setPen(frame.theme.preeditUnderline);
    painter.drawLine(
        frame.preedit.rect.bottomLeft(),
        frame.preedit.rect.bottomRight());
    painter.restore();
}

void paintCaret(QPainter& painter, const RenderFrame& frame)
{
    painter.fillRect(
        frame.preedit.text.isEmpty()
            ? frame.cursorRect
            : frame.preedit.cursorRect,
        frame.theme.cursor);
}

}

void Renderer::paint(
    QPainter& painter, const RenderFrame& frame) const
{
    painter.save();
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setClipRect(frame.exposedRect);
    painter.setFont(frame.font);
    paintBackground(painter, frame);
    paintUnderlays(painter, frame);
    paintGutter(painter, frame);
    paintTextLines(painter, frame);
    paintOverlays(painter, frame);
    paintCaret(painter, frame);
    painter.restore();
}
