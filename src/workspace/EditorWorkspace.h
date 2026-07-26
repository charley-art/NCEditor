#pragma once

#include "async/AsyncTaskService.h"
#include "clipboard/EditorClipboard.h"
#include "io/DocumentIO.h"
#include "tasks/WorkspaceTaskGate.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QTimer>
#include <QVector>

#include <memory>
#include <vector>

class EditorSession;
class EditorWorkspace : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int sessionCount READ sessionCount NOTIFY sessionCountChanged)
    Q_PROPERTY(int activeIndex READ activeIndex WRITE setActiveIndex NOTIFY activeIndexChanged)
    Q_PROPERTY(QObject* activeSession READ activeSessionObject NOTIFY activeIndexChanged)
    Q_PROPERTY(bool loading READ isLoading NOTIFY loadingChanged)
    Q_PROPERTY(bool enabled READ isEnabled NOTIFY enabledChanged)
    Q_PROPERTY(qreal ioProgress READ ioProgress NOTIFY ioStateChanged)
    Q_PROPERTY(QString ioStatus READ ioStatus NOTIFY ioStateChanged)
    Q_PROPERTY(bool canCancelLoading READ canCancelLoading NOTIFY ioStateChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)

public:
    enum Role {
        SessionRole = Qt::UserRole + 1,
        FileNameRole,
        FilePathRole,
        DirtyRole,
        ActiveRole
    };
    Q_ENUM(Role)

    explicit EditorWorkspace(QObject* parent = nullptr);
    ~EditorWorkspace() override;

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int sessionCount() const;
    int activeIndex() const;
    void setActiveIndex(int index);
    QObject* activeSessionObject() const;
    bool isLoading() const;
    bool isEnabled() const;
    qreal ioProgress() const;
    QString ioStatus() const;
    bool canCancelLoading() const;
    QString statusMessage() const;

    Q_INVOKABLE void openFile(const QString& filePath);
    Q_INVOKABLE void createNewDocument();
    Q_INVOKABLE void closeSession(int index);
    Q_INVOKABLE void discardAndCloseSession(int index);
    Q_INVOKABLE void saveAndCloseSession(int index);
    Q_INVOKABLE void saveSessionAsAndClose(int index, const QString& filePath);
    Q_INVOKABLE void saveSession(int index);
    Q_INVOKABLE void saveActiveSession();
    Q_INVOKABLE void saveSessionAs(int index, const QString& filePath);
    Q_INVOKABLE void saveActiveSessionAs(const QString& filePath);
    Q_INVOKABLE void cancelFileOperation();
    Q_INVOKABLE QObject* sessionAt(int index) const;

signals:
    void sessionCountChanged();
    void activeIndexChanged();
    void loadingChanged();
    void ioStateChanged();
    void enabledChanged();
    void statusMessageChanged();
    void errorOccurred(const QString& message);
    void closeConfirmationRequested(int index, const QString& fileName, bool requiresSaveAs);

private:
    enum class SaveCompletionAction {
        KeepOpen,
        CloseSession
    };

    enum class FileOperationKind {
        Load,
        Save
    };

    bool canOpenFile(const QString& filePath) const;
    bool hasSameDisplayNameOpened(const QString& filePath, const EditorSession* excludedSession = nullptr) const;
    int indexOfSession(EditorSession* session) const;
    void appendSession(LoadedDocument loaded);
    void beginSave(EditorSession* session,
                   TextSnapshot snapshot,
                   SaveCompletionAction completionAction =
                       SaveCompletionAction::KeepOpen);
    int startLoad(const QString& filePath);
    int startSave(const TextSnapshot& snapshot);
    void cancelFileOperations();
    bool startSaveAs(int index,
                     const QString& filePath,
                     SaveCompletionAction completionAction =
                         SaveCompletionAction::KeepOpen);
    void removeSession(int index);
    void handleLoadFinished(int operationId, const LoadResult& result);
    void handleSaveFinished(int operationId, const SaveResult& result);
    bool hasPendingSaveForSession(const EditorSession* session) const;
    bool hasPendingSavePath(const QString& filePath) const;
    void emitRowChanged(int row, const QVector<int>& roles);
    void updateSessionEnabled();
    bool rejectIfBusy();
    void showStatusMessage(const QString& message);

private:
    static constexpr int MaxSessionCount = 4;

    struct PendingFileOperation {
        FileOperationKind kind = FileOperationKind::Load;
        int operationId = -1;
        QString filePath;
        HeavyTaskToken taskToken;
        QPointer<EditorSession> session;
        SaveCompletionAction completionAction = SaveCompletionAction::KeepOpen;
        qreal progress = 0.0;
    };

    WorkspaceTaskGate m_taskGate;
    AsyncTaskService m_asyncTaskService;
    DocumentIO m_documentIO;
    EditorClipboard m_clipboard;
    std::vector<std::unique_ptr<EditorSession>> m_sessions;
    std::unique_ptr<PendingFileOperation> m_pendingFileOperation;
    QTimer m_statusTimer;
    QString m_transientStatusMessage;
    bool m_shuttingDown = false;
    int m_nextOperationId = 0;
    int m_nextUntitledNumber = 1;
    int m_activeIndex = -1;
};
