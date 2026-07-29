#include "rendering/RenderFrame.h"

#include <QGlyphRun>
#include <QTextLayout>

#include <algorithm>

namespace {

void appendGlyphSegment(
    QVector<RenderGlyphRun>* target,
    const QTextLine& line,
    int start,
    int length,
    const QColor& color)
{
    if (!target || !line.isValid() || length <= 0) {
        return;
    }

    const QList<QGlyphRun> glyphs =
        line.glyphRuns(start, length);
    for (const QGlyphRun& glyphRun : glyphs) {
        RenderGlyphRun prepared;
        prepared.glyphs = glyphRun;
        prepared.color = color;
        target->append(prepared);
    }
}

QVector<RenderGlyphRun> prepareGlyphRuns(
    const std::shared_ptr<QTextLayout>& layout,
    const QVector<RenderFormatRange>& formats,
    const QColor& defaultColor)
{
    QVector<RenderGlyphRun> result;
    if (!layout || layout->text().isEmpty()) {
        return result;
    }

    const QTextLine line = layout->lineAt(0);
    if (!line.isValid()) {
        return result;
    }

    int textOffset = 0;
    for (const RenderFormatRange& format : formats) {
        const int start = std::max(
            textOffset,
            std::min(format.start, layout->text().length()));
        const int end = std::max(
            start,
            std::min(
                format.start + format.length,
                layout->text().length()));
        appendGlyphSegment(
            &result,
            line,
            textOffset,
            start - textOffset,
            defaultColor);
        appendGlyphSegment(
            &result,
            line,
            start,
            end - start,
            format.color);
        textOffset = end;
    }
    appendGlyphSegment(
        &result,
        line,
        textOffset,
        layout->text().length() - textOffset,
        defaultColor);
    return result;
}

QColor colorForDecoration(
    DecorationKind kind, const RenderTheme& theme)
{
    switch (kind) {
    case DecorationKind::SyntaxCommand:
        return theme.syntaxCommand;
    case DecorationKind::SyntaxAddress:
        return theme.syntaxAddress;
    case DecorationKind::SyntaxNumber:
        return theme.syntaxNumber;
    case DecorationKind::SyntaxComment:
        return theme.syntaxComment;
    default:
        return theme.text;
    }
}

}

RenderFrame composeRenderFrame(
    const EditorLayoutSnapshot& layout,
    const EditorViewState& state,
    const EditorViewConfig& config,
    const QRectF& exposedRect,
    qreal devicePixelRatio)
{
    RenderFrame frame;
    frame.exposedRect = exposedRect;
    frame.devicePixelRatio = devicePixelRatio;
    frame.font = layout.font;
    frame.lineHeight = layout.lineHeight;
    frame.charWidth = layout.charWidth;
    frame.gutterWidth = layout.gutterWidth;
    frame.theme = config.theme;
    frame.gutterRect = QRectF(
        0.0, 0.0, layout.gutterWidth, layout.viewportSize.height());
    frame.textClipRect = QRectF(
        layout.gutterWidth,
        0.0,
        std::max<qreal>(
            0.0, layout.viewportSize.width() - layout.gutterWidth),
        layout.viewportSize.height());

    const PreparedLine* cursorLine =
        layout.lineForOffset(state.cursorOffset);
    if (cursorLine) {
        frame.currentLineRect = QRectF(
            0.0,
            cursorLine->numberRect.y(),
            layout.viewportSize.width(),
            layout.lineHeight);
        frame.currentLineIndicatorRect =
            cursorLine->lineIndicatorRect;
        const QSizeF triangleSize =
            config.layout.lineIndicatorTriangleSize;
        const QPointF center =
            frame.currentLineIndicatorRect.center();
        const qreal halfWidth =
            triangleSize.width() / 2.0;
        const qreal halfHeight =
            triangleSize.height() / 2.0;
        frame.currentLineIndicator
            << QPointF(
                   center.x() - halfWidth,
                   center.y() - halfHeight)
            << QPointF(
                   center.x() + halfWidth,
                   center.y())
            << QPointF(
                   center.x() - halfWidth,
                   center.y() + halfHeight);
    }
    frame.cursorRect = layout.cursorRect(state.cursorOffset);
    frame.selectionRects = layout.rectsForRange(state.selection);

    frame.lines.reserve(layout.lines.size());
    for (const PreparedLine& prepared : layout.lines) {
        RenderLine line;
        line.lineNumber = prepared.lineNumber + 1;
        line.numberRect = prepared.numberRect;
        line.fixedAdvance = prepared.fixedAdvance;
        line.layoutFirstColumn = prepared.layoutFirstColumn;
        line.layoutPosition = prepared.fullTextPosition;
        if (prepared.fixedAdvance) {
            line.text = prepared.visibleText;
            line.textPosition = prepared.textPosition;
        } else {
            line.text = prepared.text;
            line.textPosition = prepared.fullTextPosition;
        }

        const int textStart = prepared.lineStartOffset
            + (prepared.fixedAdvance
                   ? prepared.firstColumn
                   : prepared.layoutFirstColumn);
        const int textEnd = textStart + line.text.length();
        for (const TextDecoration& decoration : state.decorations) {
            if (decoration.kind == DecorationKind::SearchMatch
                || decoration.kind
                    == DecorationKind::CurrentSearchMatch) {
                continue;
            }
            const int start = std::max(decoration.offset, textStart);
            const int end = std::min(
                decoration.offset + decoration.length, textEnd);
            if (end <= start) {
                continue;
            }
            RenderFormatRange format;
            format.start = start - textStart;
            format.length = end - start;
            format.color =
                colorForDecoration(decoration.kind, frame.theme);
            line.formats.append(format);
        }
        std::sort(
            line.formats.begin(),
            line.formats.end(),
            [](const RenderFormatRange& left,
               const RenderFormatRange& right) {
                return left.start < right.start;
            });
        if (!line.fixedAdvance) {
            line.glyphRuns = prepareGlyphRuns(
                prepared.textLayout,
                line.formats,
                frame.theme.text);
        }
        frame.lines.append(std::move(line));
    }

    for (const TextDecoration& decoration : state.decorations) {
        if (decoration.kind != DecorationKind::SearchMatch
            && decoration.kind
                != DecorationKind::CurrentSearchMatch) {
            continue;
        }
        SelectionRange range;
        range.anchor = decoration.offset;
        range.head = decoration.offset + decoration.length;
        const bool current =
            decoration.kind == DecorationKind::CurrentSearchMatch;
        const QVector<QRectF> rects = layout.rectsForRange(range);
        for (const QRectF& rect : rects) {
            RenderSearchRect search;
            search.rect = rect;
            search.current = current;
            frame.searchRects.append(search);
        }
    }

    if (!layout.preedit.text.isEmpty()) {
        const QRectF base = layout.cursorRect(state.cursorOffset);
        frame.preedit.text = layout.preedit.text;
        frame.preedit.fixedAdvance =
            layout.preedit.fixedAdvance;
        if (!layout.preedit.fixedAdvance) {
            frame.preedit.glyphRuns = prepareGlyphRuns(
                layout.preedit.textLayout,
                QVector<RenderFormatRange>(),
                frame.theme.text);
        }
        frame.preedit.rect = QRectF(
            base.x(),
            base.y() - 2.0,
            std::max(layout.charWidth, layout.preedit.width),
            layout.lineHeight);
        frame.preedit.cursorRect =
            base.translated(layout.preedit.cursorAdvance, 0.0);
    }
    return frame;
}
