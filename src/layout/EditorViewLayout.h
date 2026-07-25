#pragma once

#include "layout/VisibleTextRange.h"
#include "state/SelectionRange.h"

#include <QFont>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QVector>

class TextDocumentReader;

class EditorViewLayout {
public:
    explicit EditorViewLayout(const TextDocumentReader& document);

    QFont editorFont() const;
    qreal lineHeight() const;
    qreal charWidth() const;
    qreal gutterWidth() const;
    QSizeF viewportSize() const;
    qreal scrollX() const;
    qreal scrollY() const;
    int firstVisibleLine() const;
    int lastVisibleLine() const;
    VisibleTextRange visibleTextRange() const;

    bool setViewportSize(const QSizeF& size, int anchorOffset = 0);
    void reset();
    bool scrollBy(qreal dx, qreal dy, int anchorOffset);
    bool setScroll(qreal x, qreal y, int anchorOffset);
    bool ensureOffsetVisible(int offset);
    void updateVisibleRange();

    qreal verticalPosition() const;
    qreal verticalSize() const;
    qreal horizontalPosition(int anchorOffset) const;
    qreal horizontalSize(int anchorOffset) const;
    bool setVerticalPosition(qreal position, int anchorOffset);
    bool setHorizontalPosition(qreal position, int anchorOffset);

    qreal lineToY(int line) const;
    int yToLine(qreal y) const;
    QRectF cursorRect(int offset) const;
    int positionAt(const QPointF& point) const;
    QVector<QRectF> selectionRects(const SelectionRange& selection) const;
    qreal contentWidth(int anchorOffset) const;

#ifdef QT_TESTLIB_LIB
    qreal gutterWidth(const TextDocumentReader&) const { return gutterWidth(); }
    QRectF cursorRect(int offset,
                      const TextDocumentReader&,
                      const EditorViewLayout&) const { return cursorRect(offset); }
    int positionAt(const QPointF& point,
                   const TextDocumentReader&,
                   const EditorViewLayout&) const { return positionAt(point); }
    QVector<QRectF> selectionRects(const SelectionRange& selection,
                                   const TextDocumentReader&,
                                   const EditorViewLayout&) const {
        return selectionRects(selection);
    }
#endif

private:
    qreal maximumScrollY() const;
    qreal maximumScrollX(int anchorOffset) const;
    static qreal clampUnit(qreal value);

    const TextDocumentReader& m_document;
    QFont m_font;
    qreal m_charWidth = 1.0;
    qreal m_lineHeight = 20.0;
    qreal m_scrollX = 0.0;
    qreal m_scrollY = 0.0;
    QSizeF m_viewportSize;
    int m_firstVisibleLine = 0;
    int m_lastVisibleLine = 0;
};
