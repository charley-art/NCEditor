#pragma once

#include <QColor>
#include <QFont>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVector>

struct RenderFormatRange {
    int start = 0;
    int length = 0;
    QColor color;
};

struct RenderLine {
    int lineNumber = 0;
    QRectF numberRect;
    QPointF textPosition;
    QString text;
    QVector<RenderFormatRange> formats;
};

struct RenderSearchRect {
    QRectF rect;
    bool current = false;
};

struct RenderPreedit {
    QString text;
    QRectF rect;
    QRectF cursorRect;
};

struct RenderTheme {
    QColor background = QColor(15, 22, 35);
    QColor gutterBackground = QColor(15, 22, 35);
    QColor gutterText = QColor(104, 113, 129);
    QColor gutterDivider = QColor(37, 47, 66);
    QColor text = QColor(235, 240, 247);
    QColor currentLine = QColor(0, 78, 54);
    QColor selection = QColor(40, 92, 143, 170);
    QColor search = QColor(116, 86, 20, 150);
    QColor currentSearch = QColor(255, 173, 51, 150);
    QColor currentSearchBorder = QColor(255, 212, 84);
    QColor cursor = QColor(230, 237, 246);
    QColor preeditBackground = QColor(31, 48, 69);
    QColor preeditUnderline = QColor(100, 217, 255);
};

struct RenderContext {
    QRectF exposedRect;
    QRectF textClipRect;
    QRectF gutterRect;
    QRectF currentLineRect;
    QRectF cursorRect;
    QFont font;
    QVector<RenderLine> lines;
    QVector<QRectF> selectionRects;
    QVector<RenderSearchRect> searchRects;
    RenderPreedit preedit;
    RenderTheme theme;
    qreal lineHeight = 20.0;
    qreal gutterWidth = 0.0;
    qreal devicePixelRatio = 1.0;
};
