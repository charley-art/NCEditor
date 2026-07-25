#include "rendering/Renderer.h"

#include <QPainter>
#include <QTextCharFormat>
#include <QTextLayout>

#include <limits>

void Renderer::paint(QPainter& painter, const RenderContext& context) const
{
    painter.save();
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setClipRect(context.exposedRect);
    painter.setFont(context.font);
    painter.fillRect(context.exposedRect, context.theme.background);
    painter.fillRect(context.currentLineRect, context.theme.currentLine);

    for (const RenderSearchRect& search : context.searchRects) {
        painter.setPen(search.current ? context.theme.currentSearchBorder : Qt::NoPen);
        painter.setBrush(search.current ? context.theme.currentSearch : context.theme.search);
        painter.drawRect(search.rect.adjusted(0.0, 2.0, 0.0, -2.0));
    }

    painter.setPen(Qt::NoPen);
    painter.setBrush(context.theme.selection);
    for (const QRectF& rect : context.selectionRects) {
        painter.drawRect(rect);
    }

    painter.fillRect(context.gutterRect, context.theme.gutterBackground);
    painter.setPen(context.theme.gutterText);
    for (const RenderLine& line : context.lines) {
        painter.drawText(line.numberRect,
                         Qt::AlignRight | Qt::AlignVCenter,
                         QString::number(line.lineNumber));
    }
    painter.setPen(context.theme.gutterDivider);
    painter.drawLine(QPointF(context.gutterWidth - 0.5, context.gutterRect.top()),
                     QPointF(context.gutterWidth - 0.5, context.gutterRect.bottom()));

    painter.save();
    painter.setClipRect(context.textClipRect);
    for (const RenderLine& line : context.lines) {
        if (line.text.isEmpty()) {
            continue;
        }
        QVector<QTextLayout::FormatRange> formats;
        formats.reserve(line.formats.size());
        for (const RenderFormatRange& source : line.formats) {
            QTextLayout::FormatRange range;
            range.start = source.start;
            range.length = source.length;
            range.format.setForeground(source.color);
            formats.append(range);
        }
        QTextLayout layout(line.text, context.font);
        layout.setFormats(formats);
        layout.beginLayout();
        QTextLine textLine = layout.createLine();
        textLine.setLineWidth(std::numeric_limits<qreal>::max());
        layout.endLayout();
        painter.setPen(context.theme.text);
        layout.draw(&painter, line.textPosition);
    }

    if (!context.preedit.text.isEmpty()) {
        painter.fillRect(context.preedit.rect, context.theme.preeditBackground);
        painter.setPen(context.theme.text);
        painter.drawText(context.preedit.rect,
                         Qt::AlignLeft | Qt::AlignVCenter,
                         context.preedit.text);
        painter.setPen(context.theme.preeditUnderline);
        painter.drawLine(context.preedit.rect.bottomLeft(),
                         context.preedit.rect.bottomRight());
    }
    painter.restore();

    painter.fillRect(context.preedit.text.isEmpty()
                         ? context.cursorRect
                         : context.preedit.cursorRect,
                     context.theme.cursor);
    painter.restore();
}
