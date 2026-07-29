#pragma once

#include "clipboard/EditorClipboard.h"
#include "editing/EditorError.h"
#include "io/DocumentIO.h"
#include "tasks/WorkspaceTaskManager.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QVector>

#include <memory>
#include <vector>

class EditorSession;
class CurrentFindSession;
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
    Q_PROPERTY(QObject* currentFindSession READ currentFindSessionObject CONSTANT)
    Q_PROPERTY(QStringList recentFilePaths READ recentFilePaths
               NOTIFY recentFilePathsChanged)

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
    QObject* currentFindSessionObject() const;
    QStringList recentFilePaths() const;

    Q_INVOKABLE void openFile(const QString& filePath);
    Q_INVOKABLE void openAdditionalFile(const QString& filePath);
    Q_INVOKABLE void switchSessionFile(
        int sessionIndex,
        const QString& filePath);
    Q_INVOKABLE void createNewDocument();
    Q_INVOKABLE void closeSession(int index);
    Q_INVOKABLE void savePendingSessionAction();
    Q_INVOKABLE bool savePendingSessionActionAs(
        const QString& filePath);
    Q_INVOKABLE void discardPendingSessionAction();
    Q_INVOKABLE void cancelPendingSessionAction();
    Q_INVOKABLE void saveSession(int index);
    Q_INVOKABLE void saveActiveSession();
    Q_INVOKABLE void saveSessionAs(int index, const QString& filePath);
    Q_INVOKABLE void saveActiveSessionAs(const QString& filePath);
    Q_INVOKABLE void cancelFileOperation();
    Q_INVOKABLE QObject* sessionAt(int index) const;
    Q_INVOKABLE bool beginFind();

signals:
    void sessionCountChanged();
    void activeIndexChanged();
    void loadingChanged();
    void ioStateChanged();
    void enabledChanged();
    void statusMessageChanged();
    void recentFilePathsChanged();
    void errorOccurred(EditorErrorCode error);
    void pendingSessionActionConfirmationRequested(
        const QString& fileName,
        bool requiresSaveAs,
        const QString& actionDescription);

private:
    enum class WorkspaceOperationType {
        OpenFile,
        ReplaceWithNewDocument,
        ReplaceWithFile,
        Save,
        CloseSession
    };

    bool canLoadFile(
        const QString& filePath,
        const EditorSession* replacementTarget,
        bool addsSession);
    bool hasSameDisplayNameOpened(const QString& filePath, const EditorSession* excludedSession = nullptr) const;
    int indexOfSession(EditorSession* session) const;
    int indexOfSessionByFilePath(
        const QString& filePath) const;
    QString normalizeFilePath(
        const QString& filePath) const;
    bool sameFilePath(
        const QString& left,
        const QString& right) const;
    void recordRecentFile(const QString& filePath);
    void removeRecentFile(const QString& filePath);
    LoadedDocument makeUntitledDocument();
    std::unique_ptr<EditorSession> createSession(
        LoadedDocument loaded);
    void connectSession(EditorSession* session);
    bool appendSession(LoadedDocument loaded);
    bool replaceSession(
        EditorSession* target,
        LoadedDocument loaded);
    void beginLoad(
        const QString& filePath,
        EditorSession* replacementTarget);
    void requestWorkspaceOperation(
        WorkspaceOperationType type,
        EditorSession* session,
        const QString& filePath = QString());
    void executeWorkspaceOperation();
    void clearWorkspaceOperation();
    void beginSave(EditorSession* session,
                   TextSnapshot snapshot,
                   WorkspaceOperationType operationType);
    void cancelFileOperations();
    bool startSaveAs(int index,
                     const QString& filePath,
                     WorkspaceOperationType operationType);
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
    static constexpr int MaxRecentFileCount = 5;

    struct WorkspaceOperation {
        enum class Stage {
            AwaitingConfirmation,
            Loading,
            Saving
        };

        WorkspaceOperationType type =
            WorkspaceOperationType::OpenFile;
        Stage stage = Stage::AwaitingConfirmation;
        int operationId = -1;
        int taskId = -1;
        QString requestedFilePath;
        QString taskFilePath;
        QPointer<EditorSession> session;
        qreal progress = 0.0;
    };

    WorkspaceTaskManager m_taskManager;
    EditorClipboard m_clipboard;
    std::unique_ptr<CurrentFindSession> m_currentFindSession;
    std::vector<std::unique_ptr<EditorSession>> m_sessions;
    std::unique_ptr<WorkspaceOperation> m_operation;
    QTimer m_statusTimer;
    QStringList m_recentFilePaths;
    QString m_transientStatusMessage;
    bool m_shuttingDown = false;
    int m_nextOperationId = 0;
    int m_nextUntitledNumber = 1;
    int m_activeIndex = -1;
};
