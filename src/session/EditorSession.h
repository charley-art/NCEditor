#pragma once

#include "editing/EditorError.h"
#include "io/DocumentTransfer.h"

#include <QObject>
#include <QPair>
#include <QVector>

#include <memory>

class DocumentModel;
class EditorClipboard;
class EditCommand;
enum class EditDirection;
class EditorCursor;
class EditorLineWindowModel;
class FindTarget;
class EditorWorkspace;
class TextDecorationStore;
struct EditResult;

class EditorSession : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString fileName READ fileName NOTIFY filePathChanged)
    Q_PROPERTY(QString filePath READ filePath NOTIFY filePathChanged)
    Q_PROPERTY(bool dirty READ isDirty NOTIFY dirtyChanged)
    Q_PROPERTY(bool enabled READ isEnabled NOTIFY interactionEnabledChanged)
    Q_PROPERTY(QObject* lineModel READ lineModel CONSTANT)
    Q_PROPERTY(bool multiSelectMode READ multiSelectMode WRITE setMultiSelectMode NOTIFY multiSelectModeChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)

public:
    EditorSession(EditorClipboard& clipboard,
                  QObject* parent = nullptr);
#ifdef QT_TESTLIB_LIB
    explicit EditorSession(QObject* parent = nullptr,
                           EditorClipboard* clipboard = nullptr);
#endif
    ~EditorSession() override;

    bool initialize(LoadedDocument loaded);
    void shutdown();

    QString fileName() const;
    QString filePath() const;
    bool isDirty() const;
    void setFilePath(const QString& filePath);
    TextSnapshot createSaveSnapshot() const;
    void markSaved(int savedRevision, int savedContentStateId);

    const DocumentModel* document() const;
    EditorCursor* cursor();
    const EditorCursor* cursor() const;
    QObject* lineModel() const;
#ifdef QT_TESTLIB_LIB
    TextDecorationStore* decorationStore();
    FindTarget* findTargetForTests() const;
    DocumentModel* mutableDocumentForTests();
    EditorLineWindowModel* lineWindowModelForTests();
    bool canUndo() const;
    bool canRedo() const;
#endif

    void insertText(const QString& text);
    Q_INVOKABLE void deleteBackward();
    Q_INVOKABLE void deleteForward();
#ifdef QT_TESTLIB_LIB
    void replaceRange(int offset, int length, const QString& text);
    void replaceRanges(const QVector<QPair<int, int>>& ranges, const QString& text);
#endif

    bool multiSelectMode() const;
    void setMultiSelectMode(bool enabled);
    bool hasSelection() const;
    bool isEnabled() const;
    void setEnabled(bool enabled);

    Q_INVOKABLE void setCursorAtLineColumn(
        int line, int column, bool extend);
    Q_INVOKABLE bool applyActiveLineEdit(
        const QString& previousText,
        const QString& nextText,
        int cursorColumn);
    Q_INVOKABLE void moveCursorLeft();
    Q_INVOKABLE void moveCursorRight();
    Q_INVOKABLE void moveCursorUp();
    Q_INVOKABLE void moveCursorDown();
    Q_INVOKABLE void moveCursorToLineStart();
    Q_INVOKABLE void moveCursorToLineEnd();
    Q_INVOKABLE void moveCursorPageUp();
    Q_INVOKABLE void moveCursorPageDown();
    Q_INVOKABLE void insertLineBreak();
    Q_INVOKABLE void copySelection();
    Q_INVOKABLE void cutSelection();
    Q_INVOKABLE void paste();
    Q_INVOKABLE void deleteSelection();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void clearSelection();

signals:
    void cursorChanged();
    void selectionChanged();
    void dirtyChanged();
    void filePathChanged();
    void multiSelectModeChanged();
    void historyChanged();
    void interactionEnabledChanged();
    void errorOccurred(EditorErrorCode error);

private:
    friend class EditorWorkspace;
    class SessionFindTarget;
#ifndef QT_TESTLIB_LIB
    EditorSession(QObject* parent,
                  EditorClipboard* clipboard);
#endif
    void applyCommand(EditCommand command);
    void applyHistory(EditDirection direction);
    void finishEdit(const EditResult& result);
#ifndef QT_TESTLIB_LIB
    void replaceRange(int offset, int length, const QString& text);
    void replaceRanges(const QVector<QPair<int, int>>& ranges,
                       const QString& text);
#endif
    bool copySelectionToEditorClipboard();
    static QString normalizeLineEndings(const QString& text);
    FindTarget* findTarget() const;

    std::unique_ptr<DocumentModel> m_document;
    std::unique_ptr<EditorCursor> m_cursor;
    std::unique_ptr<TextDecorationStore> m_decorationStore;
    std::unique_ptr<EditorLineWindowModel> m_lineModel;
    std::unique_ptr<SessionFindTarget> m_findTarget;
    EditorClipboard* m_clipboard = nullptr;
    bool m_multiSelectMode = false;
    bool m_enabled = true;
    bool m_shuttingDown = false;
};
