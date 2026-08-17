#pragma once

#include "editing/EditTypes.h"

#include <QFont>
#include <QHash>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVector>

#include <memory>

class TextDocumentReader;
class QTextLayout;

struct TextLayoutOptions {
    TextLayoutOptions();

    QFont font;
    qreal minimumLineHeight = 30.0;
    qreal verticalPadding = 0.0;
    qreal horizontalTrailingSpace = 24.0;
    QSizeF lineIndicatorBoxSize = QSizeF(24.0, 24.0);
    QSizeF lineIndicatorTriangleSize = QSizeF(12.0, 14.0);
    qreal lineIndicatorSpacing = 4.0;
    qreal gutterLeftPadding = 8.0;
    qreal textLeftPadding = 4.0;
    int horizontalOverscanColumns = 2;
    int maximumCachedLineCount = 256;
    int maximumCachedQChars = 2 * 1024 * 1024;
    int maximumShapedLineQChars = 1024;
};

struct PreparedLine {
    int lineNumber = 0;
    int lineStartOffset = 0;
    int lineLength = 0;
    int firstColumn = 0;
    int layoutFirstColumn = 0;
    bool hasLineBreak = false;
    bool fixedAdvance = true;
    QString text;
    QString visibleText;
    QRectF numberRect;
    QRectF lineIndicatorRect;
    QPointF textPosition;
    QPointF fullTextPosition;
    qreal width = 0.0;
    std::shared_ptr<QTextLayout> textLayout;
};

struct PreparedInlineText {
    QString text;
    bool fixedAdvance = true;
    qreal width = 0.0;
    qreal cursorAdvance = 0.0;
    std::shared_ptr<QTextLayout> textLayout;
};

struct EditorLayoutSnapshot {
    int documentRevision = -1;
    int documentLength = 0;
    int firstVisibleLine = 0;
    int lastVisibleLine = -1;
    int visibleStartOffset = 0;
    int visibleEndOffset = 0;
    qreal lineHeight = 20.0;
    qreal charWidth = 8.0;
    qreal gutterWidth = 0.0;
    qreal scrollX = 0.0;
    qreal scrollY = 0.0;
    QSizeF viewportSize;
    QFont font;
    QVector<PreparedLine> lines;
    PreparedInlineText preedit;

    QRectF cursorRect(int offset) const;
    QRectF preeditCursorRect(int offset) const;
    QVector<QRectF> rectsForRange(const SelectionRange& selection) const;
    int offsetAtViewPoint(const QPointF& point) const;
    const PreparedLine* lineForOffset(int offset) const;
    const PreparedLine* lineAt(int lineNumber) const;
};

class EditorViewLayout {
public:
    explicit EditorViewLayout(
        const TextDocumentReader& document,
        const TextLayoutOptions& options = TextLayoutOptions());

    QFont editorFont() const;
    int fontPixelSize() const;
    qreal lineHeight() const;
    qreal charWidth() const;
    qreal gutterWidth() const;
    QSizeF viewportSize() const;
    qreal scrollX() const;
    qreal scrollY() const;
    int firstVisibleLine() const;
    int lastVisibleLine() const;

    bool setViewportSize(const QSizeF& size, int anchorOffset = 0);
    bool setFontPixelSize(int pixelSize, int anchorOffset);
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

    EditorLayoutSnapshot prepareLayout(
        const QString& preeditText = QString(),
        int preeditCursor = 0) const;
    void invalidate(const DocumentChange& change);

    qreal contentWidth(int anchorOffset) const;

#ifdef QT_TESTLIB_LIB
    int cachedLineCountForTests() const { return m_lineCache.size(); }
    int preparedLineCountForTests() const { return m_preparedLineCount; }
    qreal gutterWidth(const TextDocumentReader&) const { return gutterWidth(); }
#endif

private:
    qreal maximumScrollY() const;
    qreal maximumScrollX(int anchorOffset) const;
    static qreal clampUnit(qreal value);
    struct CachedLine;
    std::shared_ptr<CachedLine> cachedLine(int line) const;
    void touchCacheLine(int line) const;
    void trimLineCache() const;
    void clearLineCache();
    qreal lineToY(int line) const;
    QRectF cursorRectForOffset(int offset) const;
    qreal xForOffset(int offset) const;
    qreal advanceToColumn(
        const std::shared_ptr<CachedLine>& line,
        int column) const;
    int columnAtX(
        const std::shared_ptr<CachedLine>& line,
        qreal x) const;
    qreal lineAdvanceToColumn(int line, int column) const;
    qreal lineWidth(int line) const;
    PreparedInlineText prepareInlineText(
        const QString& text, int cursorPosition) const;
    static bool isAsciiText(const QString& text);

    const TextDocumentReader& m_document;
    TextLayoutOptions m_options;
    QFont m_font;
    bool m_fixedPitch = false;
    qreal m_charWidth = 1.0;
    qreal m_lineHeight = 20.0;
    qreal m_scrollX = 0.0;
    qreal m_scrollY = 0.0;
    QSizeF m_viewportSize;
    int m_firstVisibleLine = 0;
    int m_lastVisibleLine = 0;
    mutable QHash<int, std::shared_ptr<CachedLine>> m_lineCache;
    mutable QList<int> m_lineCacheLru;
    mutable qint64 m_cachedQChars = 0;
    mutable qreal m_knownContentWidth = 0.0;
    mutable int m_preparedLineCount = 0;

};
