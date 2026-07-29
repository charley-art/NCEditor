#pragma once

#include "editing/EditTypes.h"

#include <QFont>
#include <QHash>
#include <QList>
#include <QSizeF>

#include <memory>

class TextDocumentReader;
class QTextLayout;

struct TextLayoutOptions {
    TextLayoutOptions();

    QFont font;
    qreal minimumLineHeight = 30.0;
    qreal horizontalTrailingSpace = 24.0;
    qreal gutterWidth = 96.0;
    int maximumCachedLineCount = 256;
    int maximumCachedQChars = 2 * 1024 * 1024;
    int maximumShapedLineQChars = 1024;
};

class EditorViewLayout {
public:
    explicit EditorViewLayout(
        const TextDocumentReader& document,
        const TextLayoutOptions& options = TextLayoutOptions());

    qreal lineHeight() const;
    QSizeF viewportSize() const;
    qreal scrollX() const;
    qreal scrollY() const;
    int firstVisibleLine() const;
    int lastVisibleLine() const;

    bool setViewportSize(
        const QSizeF& size,
        int anchorOffset = 0);
    void reset();
    bool scrollBy(
        qreal dx,
        qreal dy,
        int anchorOffset);
    bool setScroll(
        qreal x,
        qreal y,
        int anchorOffset);
    bool ensureOffsetVisible(int offset);
    void updateVisibleRange();

    qreal verticalPosition() const;
    qreal verticalSize() const;
    qreal horizontalPosition(int anchorOffset) const;
    qreal horizontalSize(int anchorOffset) const;
    bool setVerticalPosition(
        qreal position,
        int anchorOffset);
    bool setHorizontalPosition(
        qreal position,
        int anchorOffset);

    void invalidate(const DocumentChange& change);

private:
    struct CachedLine;

    std::shared_ptr<CachedLine> cachedLine(
        int line) const;
    void touchCacheLine(int line) const;
    void trimLineCache() const;
    void clearLineCache();
    qreal lineAdvanceToColumn(
        int line,
        int column) const;
    qreal lineWidth(int line) const;
    qreal contentWidth(int anchorOffset) const;
    qreal maximumScrollY() const;
    qreal maximumScrollX(int anchorOffset) const;
    static qreal clampUnit(qreal value);

    const TextDocumentReader& m_document;
    TextLayoutOptions m_options;
    QFont m_font;
    qreal m_charWidth = 1.0;
    qreal m_lineHeight = 30.0;
    qreal m_scrollX = 0.0;
    qreal m_scrollY = 0.0;
    QSizeF m_viewportSize;
    int m_firstVisibleLine = 0;
    int m_lastVisibleLine = 0;
    mutable QHash<
        int,
        std::shared_ptr<CachedLine>> m_lineCache;
    mutable QList<int> m_lineCacheLru;
    mutable qint64 m_cachedQChars = 0;
    mutable qreal m_knownContentWidth = 0.0;
};
