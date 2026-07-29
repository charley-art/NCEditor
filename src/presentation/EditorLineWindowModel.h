#pragma once

#include <QAbstractListModel>
#include <QString>
#include <QVector>

class DocumentModel;
class EditorCursor;
class EditorViewLayout;
class TextDecorationStore;

class EditorLineWindowModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int windowStartLine READ windowStartLine NOTIFY windowChanged)
    Q_PROPERTY(int visibleLineCount READ visibleLineCount NOTIFY windowChanged)
    Q_PROPERTY(int totalLineCount READ totalLineCount NOTIFY windowChanged)
    Q_PROPERTY(qreal contentY READ contentY NOTIFY windowChanged)
    Q_PROPERTY(qreal lineHeight READ lineHeight NOTIFY windowChanged)

public:
    enum Role {
        DocumentLineRole = Qt::UserRole + 1,
        LineNumberRole,
        LineStartOffsetRole,
        PlainTextRole,
        DisplayTextRole,
        RichTextEnabledRole,
        CurrentLineRole,
        CursorColumnRole,
        SelectionStartRole,
        SelectionEndRole,
        SelectionIncludesNewlineRole
    };

    EditorLineWindowModel(
        const DocumentModel& document,
        const EditorCursor& cursor,
        const EditorViewLayout& layout,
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

    void refresh();

signals:
    void windowChanged();

private:
    struct LineData {
        int documentLine = 0;
        int lineStartOffset = 0;
        QString plainText;
        QString displayText;
        int cursorColumn = -1;
        int selectionStart = 0;
        int selectionEnd = 0;
        bool richTextEnabled = false;
        bool currentLine = false;
        bool selectionIncludesNewline = false;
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
    QString buildDisplayText(
        int lineStart,
        const QString& text,
        bool* richTextEnabled) const;

private:
    const DocumentModel& m_document;
    const EditorCursor& m_cursor;
    const EditorViewLayout& m_layout;
    const TextDecorationStore& m_decorations;
    QVector<LineData> m_lines;
    int m_windowStartLine = 0;
    int m_visibleLineCount = 1;
    int m_totalLineCount = 1;
    qreal m_contentY = 0.0;
};
