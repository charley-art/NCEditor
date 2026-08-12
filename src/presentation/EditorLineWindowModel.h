#pragma once

#include <QAbstractListModel>
#include <QString>
#include <QVariantList>
#include <QVector>

class EditorCursor;
class TextDecorationStore;
class TextDocumentReader;

class EditorLineWindowModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int windowStartLine READ windowStartLine NOTIFY windowChanged)
    Q_PROPERTY(int visibleLineCount READ visibleLineCount NOTIFY windowChanged)
    Q_PROPERTY(int totalLineCount READ totalLineCount NOTIFY windowChanged)
    Q_PROPERTY(qreal contentY READ contentY NOTIFY windowChanged)
    Q_PROPERTY(qreal lineHeight READ lineHeight NOTIFY viewportChanged)
    Q_PROPERTY(qreal verticalScrollPosition READ verticalScrollPosition WRITE setVerticalScrollPosition NOTIFY viewportChanged)
    Q_PROPERTY(qreal verticalScrollSize READ verticalScrollSize NOTIFY viewportChanged)
    Q_PROPERTY(QString scrollSummary READ scrollSummary NOTIFY viewportChanged)
    Q_PROPERTY(int currentLine READ currentLine NOTIFY activeLineChanged)
    Q_PROPERTY(int currentColumn READ currentColumn NOTIFY activeLineChanged)
    Q_PROPERTY(QString activeLineText READ activeLineText NOTIFY activeLineChanged)
    Q_PROPERTY(int activeLineStartOffset READ activeLineStartOffset NOTIFY activeLineChanged)
    Q_PROPERTY(int activeLineSelectionStart READ activeLineSelectionStart NOTIFY activeLineChanged)
    Q_PROPERTY(int activeLineSelectionEnd READ activeLineSelectionEnd NOTIFY activeLineChanged)

public:
    enum Role {
        DocumentLineRole = Qt::UserRole + 1,
        LineNumberRole,
        LineStartOffsetRole,
        PlainTextRole,
        SearchRangesRole,
        CurrentLineRole,
        CursorColumnRole,
        SelectionStartRole,
        SelectionEndRole,
        SelectionIncludesNewlineRole
    };

    EditorLineWindowModel(
        const TextDocumentReader& document,
        const EditorCursor& cursor,
        const TextDecorationStore& decorations,
        QObject* parent = nullptr);

    int rowCount(
        const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(
        const QModelIndex& index,
        int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int windowStartLine() const;
    int visibleLineCount() const;
    int totalLineCount() const;
    qreal contentY() const;
    qreal lineHeight() const;
    qreal verticalScrollPosition() const;
    void setVerticalScrollPosition(qreal position);
    qreal verticalScrollSize() const;
    QString scrollSummary() const;
    int currentLine() const;
    int currentColumn() const;
    QString activeLineText() const;
    int activeLineStartOffset() const;
    int activeLineSelectionStart() const;
    int activeLineSelectionEnd() const;

    int firstVisibleLine() const;
    int lastVisibleLine() const;
    int pageLineCount() const;

    Q_INVOKABLE void setViewportMetrics(
        qreal viewportHeight,
        qreal lineHeight);
    Q_INVOKABLE void setViewportMetricsAround(
        qreal viewportHeight,
        qreal lineHeight,
        qreal anchorViewportY);
    Q_INVOKABLE void scrollByPixels(qreal deltaY);
    void resetViewport();
    void notifyDocumentChanged();
    void invalidateDecorations();
    void refresh();

signals:
    void windowChanged();
    void viewportChanged();
    void activeLineChanged();
    void visibleLineRangeChanged(
        int firstLine,
        int lastLine,
        int revision);

private:
    struct LineData {
        int documentLine = 0;
        int lineStartOffset = 0;
        QString plainText;
        QVariantList searchRanges;
        int cursorColumn = -1;
        int selectionStart = 0;
        int selectionEnd = 0;
        bool selectionIncludesNewline = false;
        bool currentLine = false;
    };

    QVector<LineData> buildWindow(
        int windowStart,
        int rowCount,
        int cursorLine,
        int selectionStart,
        int selectionEnd,
        bool hasSearchDecorations) const;
    LineData buildLine(
        int documentLine,
        int cursorLine,
        int selectionStart,
        int selectionEnd,
        bool hasSearchDecorations) const;
    QVariantList buildSearchRanges(
        int lineStart,
        int lineEnd) const;
    void scheduleRefresh();
    bool ensureCursorLineVisible();
    bool setScrollY(qreal scrollY);
    qreal maximumScrollY() const;
    static qreal clampUnit(qreal value);

private:
    const TextDocumentReader& m_document;
    const EditorCursor& m_cursor;
    const TextDecorationStore& m_decorations;
    QVector<LineData> m_lines;
    int m_windowStartLine = 0;
    int m_visibleLineCount = 1;
    int m_totalLineCount = 1;
    int m_firstVisibleLine = 0;
    int m_lastVisibleLine = 0;
    qreal m_viewportHeight = 0.0;
    qreal m_lineHeight = 30.0;
    qreal m_scrollY = 0.0;
    qreal m_contentY = 0.0;
    bool m_refreshPending = false;
};
