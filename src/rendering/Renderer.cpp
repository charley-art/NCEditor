#include "rendering/Renderer.h"
#include "rendering/RenderFrame.h"

#include <QFontMetricsF>
#include <QPainter>

#include <algorithm>

namespace {

void drawGlyphRuns(
    QPainter& painter,
    const QVector<RenderGlyphRun>& glyphRuns,
    const QPointF& position)
{
    for (const RenderGlyphRun& run : glyphRuns) {
        painter.setPen(run.color);
        painter.drawGlyphRun(position, run.glyphs);
    }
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
    painter.fillRect(
        frame.currentLineRect.intersected(
            frame.gutterRect),
        frame.theme.currentLine);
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
    if (!frame.currentLineIndicator.isEmpty()) {
        painter.save();
        painter.setRenderHint(
            QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        painter.setBrush(frame.theme.lineIndicator);
        painter.drawPolygon(
            frame.currentLineIndicator);
        painter.restore();
    }
}

void paintTextLines(QPainter& painter, const RenderFrame& frame)
{
    painter.save();
    painter.setClipRect(frame.textClipRect);
    painter.setPen(frame.theme.text);
    const QFontMetricsF metrics(frame.font);
    for (const RenderLine& line : frame.lines) {
        if (line.fixedAdvance) {
            drawAsciiLine(
                painter,
                line,
                frame,
                line.textPosition.y() + metrics.ascent());
        } else {
            drawGlyphRuns(
                painter,
                line.glyphRuns,
                line.layoutPosition);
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
    if (frame.preedit.fixedAdvance) {
        painter.drawText(
            QPointF(
                frame.preedit.rect.x(),
                frame.preedit.rect.y()
                    + (frame.lineHeight - metrics.height()) / 2.0
                    + metrics.ascent()),
            frame.preedit.text);
    } else {
        drawGlyphRuns(
            painter,
            frame.preedit.glyphRuns,
            QPointF(
                frame.preedit.rect.x(),
                frame.preedit.rect.y()
                    + (frame.lineHeight - metrics.height()) / 2.0));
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
