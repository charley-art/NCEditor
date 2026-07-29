#pragma once

#include "document/PersistentRope.h"
#include "document/TextDocumentReader.h"
#include "editing/EditTypes.h"
#include "io/DocumentTransfer.h"

#include <QObject>
#include <QString>

#include <functional>
#include <memory>

class EditCommand;
enum class EditDirection;
class UndoManager;

class DocumentModel : public QObject, public TextDocumentReader {
    Q_OBJECT

public:
    explicit DocumentModel(QObject* parent = nullptr);
    ~DocumentModel() override;

    EditorErrorCode initialize(LoadedDocument loaded);
    EditResult execute(EditCommand command);
    EditResult undo();
    EditResult redo();
    bool canUndo() const;
    bool canRedo() const;
    void clearHistory();

    int length() const override;
    int lineCount() const override;
    int revision() const override;
    int savedRevision() const;
    int contentStateId() const;
    int savedContentStateId() const;
    QString filePath() const;
    QString fileName() const;
    void setFilePath(const QString& filePath);
    QString encoding() const;
    QString lineEnding() const;
    bool isDirty() const;

#ifdef QT_TESTLIB_LIB
    QString allText() const;
#endif
    QString text(int offset, int length) const override;
    QString lineText(int line) const;
    QString lineTextRange(int line, int firstColumn, int maxLength) const;
    int lineStartOffset(int line) const override;
    int lineEndOffset(int line) const override;
    int lineLength(int line) const override;
    void forEachChunk(
        const std::function<void(int offset, const QString& text)>& visitor) const;

    int lineFromOffset(int offset) const override;
    int columnFromOffset(int offset) const override;
    int offsetFromLineColumn(int line, int column) const override;
    int lineBreakCount(int offset, int length) const;

    TextSnapshot createSnapshot() const;
    TextSnapshot createSearchSnapshot() const;
    void markSaved(int savedRevision);
    void markSaved(int savedRevision, int savedContentStateId);

signals:
    void changed(const DocumentChange& change);
    void dirtyChanged();

private:
    friend class UndoManager;

    bool applyCommand(const EditCommand& command,
                      EditDirection direction,
                      int targetContentStateId,
                      DocumentChange* change,
                      EditorErrorCode* error);
    int clampOffset(int offset) const;
    EditorErrorCode validateInitialDocument(
        const LoadedDocument& loaded) const;
    EditorErrorCode validateCandidate(
        const PersistentRope& candidate,
        const EditCommand& command,
        EditDirection direction) const;
    void advanceContentState();

private:
    PersistentRope m_text;
    QString m_filePath;
    QString m_displayName;
    QString m_encoding = QStringLiteral("UTF-8");
    QString m_lineEnding = QStringLiteral("\n");
    int m_revision = 0;
    int m_savedRevision = 0;
    int m_contentStateId = 0;
    int m_savedContentStateId = 0;
    int m_nextContentStateId = 1;
    std::unique_ptr<UndoManager> m_undoManager;
};
