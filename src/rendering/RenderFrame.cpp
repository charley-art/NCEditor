#include "rendering/RenderFrame.h"

#include <QTextLayout>
#include <QTextOption>

#include <algorithm>
#include <limits>

namespace {

std::shared_ptr<QTextLayout> prepareDetachedTextLayout(
    const QString& text,
    const QFont& font)
{
    if (text.isEmpty()) {
        return std::shared_ptr<QTextLayout>();
    }
    std::shared_ptr<QTextLayout> layout(
        new QTextLayout(text, font));
    QTextOption option;
    option.setWrapMode(QTextOption::NoWrap);
    layout->setTextOption(option);
    layout->beginLayout();
    QTextLine line = layout->createLine();
    if (line.isValid()) {
        line.setLineWidth(
            std::numeric_limits<qreal>::max() / 4.0);
    }
    layout->endLayout();
    return layout;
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
    }
    frame.cursorRect = layout.cursorRect(state.cursorOffset);
    frame.selectionRects = layout.rectsForRange(state.selection);

    frame.lines.reserve(layout.lines.size());
    for (const PreparedLine& prepared : layout.lines) {
        RenderLine line;
        line.lineNumber = prepared.lineNumber + 1;
        line.numberRect = prepared.numberRect;
        line.ascii = prepared.ascii;
        line.layoutFirstColumn = prepared.layoutFirstColumn;
        line.layoutPosition = prepared.fullTextPosition;
        if (prepared.ascii) {
            line.text = prepared.visibleText;
            line.textPosition = prepared.textPosition;
        } else {
            line.text = prepared.text;
            line.textPosition = prepared.fullTextPosition;
            line.textLayout = prepareDetachedTextLayout(
                line.text, layout.font);
        }

        const int textStart = prepared.lineStartOffset
            + (prepared.ascii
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
        frame.preedit.ascii = layout.preedit.ascii;
        frame.preedit.textLayout =
            layout.preedit.ascii
                ? std::shared_ptr<QTextLayout>()
                : prepareDetachedTextLayout(
                      layout.preedit.text, layout.font);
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
