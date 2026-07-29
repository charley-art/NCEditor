#pragma once

#include "decorations/TextDecoration.h"
#include "editing/EditTypes.h"
#include "layout/EditorViewLayout.h"

#include <QColor>
#include <QFont>
#include <QGlyphRun>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <QString>
#include <QVector>

struct RenderFormatRange {
    int start = 0;
    int length = 0;
    QColor color;
};

struct RenderGlyphRun {
    QGlyphRun glyphs;
    QColor color;
};

struct RenderLine {
    int lineNumber = 0;
    QRectF numberRect;
    QPointF textPosition;
    QPointF layoutPosition;
    QString text;
    QVector<RenderFormatRange> formats;
    bool fixedAdvance = true;
    int layoutFirstColumn = 0;
    QVector<RenderGlyphRun> glyphRuns;
};

struct RenderSearchRect {
    QRectF rect;
    bool current = false;
};

struct RenderPreedit {
    QString text;
    QRectF rect;
    QRectF cursorRect;
    bool fixedAdvance = true;
    QVector<RenderGlyphRun> glyphRuns;
};

struct RenderTheme {
    QColor background = QColor(15, 22, 35);
    QColor gutterBackground = QColor(15, 22, 35);
    QColor gutterText = QColor(104, 113, 129);
    QColor gutterDivider = QColor(37, 47, 66);
    QColor text = QColor(255, 255, 255);
    QColor syntaxCommand = QColor(100, 217, 255);
    QColor syntaxAddress = QColor(145, 199, 255);
    QColor syntaxNumber = QColor(202, 255, 166);
    QColor syntaxComment = QColor(122, 196, 143);
    QColor currentLine = QColor(0, 71, 46);
    QColor lineIndicator = QColor(255, 255, 255);
    QColor selection = QColor(0, 71, 46);
    QColor search = QColor(69, 126, 206);
    QColor currentSearch = QColor(69, 126, 206);
    QColor currentSearchBorder = QColor(69, 126, 206);
    QColor cursor = QColor(230, 237, 246);
    QColor preeditBackground = QColor(31, 48, 69);
    QColor preeditUnderline = QColor(100, 217, 255);
};

struct RenderFrame {
    QRectF exposedRect;
    QRectF textClipRect;
    QRectF gutterRect;
    QRectF currentLineRect;
    QRectF currentLineIndicatorRect;
    QPolygonF currentLineIndicator;
    QRectF cursorRect;
    QFont font;
    QVector<RenderLine> lines;
    QVector<QRectF> selectionRects;
    QVector<RenderSearchRect> searchRects;
    RenderPreedit preedit;
    RenderTheme theme;
    qreal lineHeight = 20.0;
    qreal charWidth = 8.0;
    qreal gutterWidth = 0.0;
    qreal devicePixelRatio = 1.0;
};

struct EditorViewState {
    int cursorOffset = 0;
    SelectionRange selection;
    QVector<TextDecoration> decorations;
};

struct EditorViewConfig {
    TextLayoutOptions layout;
    RenderTheme theme;
};

RenderFrame composeRenderFrame(
    const EditorLayoutSnapshot& layout,
    const EditorViewState& state,
    const EditorViewConfig& config,
    const QRectF& exposedRect,
    qreal devicePixelRatio);
