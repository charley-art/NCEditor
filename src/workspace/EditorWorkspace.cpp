#include "workspace/EditorWorkspace.h"

#include "document/DocumentModel.h"
#include "editing/EditorError.h"
#include "search/CurrentFindSession.h"
#include "session/EditorSession.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

EditorWorkspace::EditorWorkspace(QObject* parent)
    : QAbstractListModel(parent)
    , m_currentFindSession(
          new CurrentFindSession(&m_taskManager))
{
    connect(&m_taskManager, &WorkspaceTaskManager::busyChanged, this, [this]() {
        updateSessionEnabled();
        emit enabledChanged();
        emit statusMessageChanged();
    });
    connect(&m_taskManager, &WorkspaceTaskManager::taskProgress,
            this, [this](int taskId, qreal progress) {
        if (!m_operation
            || m_operation->taskId != taskId) {
            return;
        }
        m_operation->progress = std::max<qreal>(
            0.0, std::min<qreal>(1.0, progress));
        emit ioStateChanged();
        emit statusMessageChanged();
    });
    m_statusTimer.setSingleShot(true);
    m_statusTimer.setInterval(5000);
    connect(&m_statusTimer, &QTimer::timeout, this, [this]() {
        if (m_transientStatusMessage.isEmpty()) {
            return;
        }
        m_transientStatusMessage.clear();
        emit statusMessageChanged();
    });
    connect(this, &EditorWorkspace::errorOccurred, this,
            [this](EditorErrorCode error) {
        showStatusMessage(EditorErrorUtil::toText(error));
    });
    connect(
        m_currentFindSession.get(),
        &CurrentFindSession::errorOccurred,
        this,
        &EditorWorkspace::errorOccurred);
}

EditorWorkspace::~EditorWorkspace()
{
    m_shuttingDown = true;
    m_currentFindSession->end();
    cancelFileOperations();
    for (const auto& session : m_sessions) {
        session->shutdown();
    }
    m_taskManager.shutdownAndWait();
    m_sessions.clear();
}

int EditorWorkspace::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(m_sessions.size());
}

QVariant EditorWorkspace::data(const QModelIndex& index, int role) const
{
    if (!index.isValid()) {
        return {};
    }

    const int row = index.row();
    if (row < 0 || row >= static_cast<int>(m_sessions.size())) {
        return {};
    }

    EditorSession* session = m_sessions[row].get();
    switch (role) {
    case SessionRole:
        return QVariant::fromValue(static_cast<QObject*>(session));
    case FileNameRole:
        return session->fileName();
    case FilePathRole:
        return session->filePath();
    case DirtyRole:
        return session->isDirty();
    case ActiveRole:
        return row == m_activeIndex;
    default:
        return {};
    }
}

QHash<int, QByteArray> EditorWorkspace::roleNames() const
{
    return {
        { SessionRole, "session" },
        { FileNameRole, "fileName" },
        { FilePathRole, "filePath" },
        { DirtyRole, "dirty" },
        { ActiveRole, "active" }
    };
}

int EditorWorkspace::sessionCount() const
{
    return static_cast<int>(m_sessions.size());
}

int EditorWorkspace::activeIndex() const
{
    return m_activeIndex;
}

void EditorWorkspace::setActiveIndex(int index)
{
    if (index < -1 || index >= static_cast<int>(m_sessions.size()) || m_activeIndex == index) {
        return;
    }

    m_currentFindSession->end();
    const int oldIndex = m_activeIndex;
    m_activeIndex = index;

    if (oldIndex >= 0) {
        emitRowChanged(oldIndex, { ActiveRole });
    }
    if (m_activeIndex >= 0) {
        emitRowChanged(m_activeIndex, { ActiveRole });
    }

    emit activeIndexChanged();
    updateSessionEnabled();
}

QObject* EditorWorkspace::activeSessionObject() const
{
    if (m_activeIndex < 0 || m_activeIndex >= static_cast<int>(m_sessions.size())) {
        return nullptr;
    }
    return m_sessions[m_activeIndex].get();
}

bool EditorWorkspace::isLoading() const
{
    return m_operation
        && (m_operation->stage
                == WorkspaceOperation::Stage::Loading
            || m_operation->stage
                == WorkspaceOperation::Stage::Saving);
}

bool EditorWorkspace::isEnabled() const
{
    return !m_taskManager.isBusy() && !m_shuttingDown;
}

qreal EditorWorkspace::ioProgress() const
{
    return isLoading() ? m_operation->progress : 0.0;
}

QString EditorWorkspace::ioStatus() const
{
    if (m_operation
        && m_operation->stage
            == WorkspaceOperation::Stage::Loading) {
        return QStringLiteral("Loading %1%").arg(static_cast<int>(ioProgress() * 100.0));
    }
    if (m_operation
        && m_operation->stage
            == WorkspaceOperation::Stage::Saving) {
        return QStringLiteral("Saving %1%").arg(static_cast<int>(ioProgress() * 100.0));
    }
    return QString();
}

bool EditorWorkspace::canCancelLoading() const
{
    return isLoading();
}

QString EditorWorkspace::statusMessage() const
{
    if (isLoading()) {
        return ioStatus();
    }
    if (m_taskManager.isBusy()) {
        return QStringLiteral("Searching...");
    }
    return m_transientStatusMessage;
}

QObject* EditorWorkspace::currentFindSessionObject() const
{
    return m_currentFindSession.get();
}

QStringList EditorWorkspace::recentFilePaths() const
{
    return m_recentFilePaths;
}

void EditorWorkspace::openFile(const QString& filePath)
{
    if (filePath.isEmpty()) {
        emit errorOccurred(EditorErrorCode::NoFileSelected);
        return;
    }
    if (rejectIfBusy()) {
        return;
    }

    EditorSession* target =
        qobject_cast<EditorSession*>(activeSessionObject());
    if (!canLoadFile(
            filePath,
            target,
            target == nullptr)) {
        return;
    }
    if (target) {
        requestWorkspaceOperation(
            WorkspaceOperationType::ReplaceWithFile,
            target,
            filePath);
        return;
    }
    beginLoad(filePath, nullptr);
}

void EditorWorkspace::openAdditionalFile(
    const QString& filePath)
{
    if (filePath.isEmpty()) {
        emit errorOccurred(EditorErrorCode::NoFileSelected);
        return;
    }
    if (rejectIfBusy()) {
        return;
    }
    if (!canLoadFile(filePath, nullptr, true)) {
        return;
    }
    beginLoad(filePath, nullptr);
}

void EditorWorkspace::switchSessionFile(
    int sessionIndex,
    const QString& filePath)
{
    if (filePath.isEmpty()) {
        emit errorOccurred(EditorErrorCode::NoFileSelected);
        return;
    }
    if (rejectIfBusy()) {
        return;
    }
    if (sessionIndex < 0
        || sessionIndex >= static_cast<int>(m_sessions.size())) {
        emit errorOccurred(EditorErrorCode::TargetSessionMissing);
        return;
    }

    const QString normalizedPath =
        normalizeFilePath(filePath);
    if (normalizedPath.isEmpty()) {
        emit errorOccurred(EditorErrorCode::InvalidFilePath);
        return;
    }

    const int existingIndex =
        indexOfSessionByFilePath(normalizedPath);
    if (existingIndex >= 0) {
        setActiveIndex(existingIndex);
        return;
    }

    setActiveIndex(sessionIndex);
    EditorSession* target = m_sessions[sessionIndex].get();
    if (sameFilePath(target->filePath(), normalizedPath)) {
        return;
    }
    if (!canLoadFile(normalizedPath, target, false)) {
        return;
    }
    requestWorkspaceOperation(
        WorkspaceOperationType::ReplaceWithFile,
        target,
        normalizedPath);
}

void EditorWorkspace::createNewDocument()
{
    if (rejectIfBusy()) {
        return;
    }
    EditorSession* target =
        qobject_cast<EditorSession*>(activeSessionObject());
    if (!target) {
        appendSession(makeUntitledDocument());
        return;
    }
    requestWorkspaceOperation(
        WorkspaceOperationType::ReplaceWithNewDocument,
        target);
}

void EditorWorkspace::closeSession(int index)
{
    if (rejectIfBusy()) {
        return;
    }
    if (index < 0 || index >= static_cast<int>(m_sessions.size())) {
        return;
    }
    EditorSession* session = m_sessions[index].get();
    if (session->isDirty()) {
        requestWorkspaceOperation(
            WorkspaceOperationType::CloseSession,
            session);
        return;
    }
    removeSession(index);
}

void EditorWorkspace::savePendingSessionAction()
{
    if (rejectIfBusy()) {
        return;
    }
    if (!m_operation
        || m_operation->stage
            != WorkspaceOperation::Stage::AwaitingConfirmation
        || !m_operation->session) {
        clearWorkspaceOperation();
        return;
    }
    EditorSession* session =
        m_operation->session.data();
    if (session->filePath().isEmpty()) {
        return;
    }
    if (!session->isDirty()) {
        executeWorkspaceOperation();
        return;
    }
    beginSave(session,
              session->createSaveSnapshot(),
              m_operation->type);
}

bool EditorWorkspace::savePendingSessionActionAs(
    const QString& filePath)
{
    if (rejectIfBusy()) {
        return false;
    }
    if (!m_operation
        || m_operation->stage
            != WorkspaceOperation::Stage::AwaitingConfirmation
        || !m_operation->session
        || filePath.isEmpty()) {
        return false;
    }
    if (m_operation->type
            == WorkspaceOperationType::ReplaceWithFile
        && sameFilePath(
            filePath,
            m_operation->requestedFilePath)) {
        emit errorOccurred(
            EditorErrorCode::SavePathConflictsWithTarget);
        return false;
    }
    const int index = indexOfSession(
        m_operation->session.data());
    if (!startSaveAs(
            index,
            filePath,
            m_operation->type)) {
        return false;
    }
    return true;
}

void EditorWorkspace::discardPendingSessionAction()
{
    if (rejectIfBusy()) {
        return;
    }
    executeWorkspaceOperation();
}

void EditorWorkspace::cancelPendingSessionAction()
{
    if (m_operation
        && m_operation->stage
            == WorkspaceOperation::Stage::AwaitingConfirmation) {
        clearWorkspaceOperation();
    }
}

void EditorWorkspace::removeSession(int index)
{
    if (index < 0 || index >= static_cast<int>(m_sessions.size())) {
        return;
    }
    EditorSession* removedSession = m_sessions[index].get();
    if (m_operation
        && m_operation->session == removedSession) {
        clearWorkspaceOperation();
    }
    m_currentFindSession->end();
    removedSession->shutdown();
    beginRemoveRows(QModelIndex(), index, index);
    m_sessions.erase(m_sessions.begin() + index);
    endRemoveRows();

    emit sessionCountChanged();

    if (m_sessions.empty()) {
        if (m_activeIndex != -1) {
            m_activeIndex = -1;
            emit activeIndexChanged();
        }
    } else if (m_activeIndex == index) {
        m_activeIndex = -1;
        setActiveIndex(std::min(index, static_cast<int>(m_sessions.size()) - 1));
    } else if (m_activeIndex > index) {
        m_activeIndex -= 1;
        emit activeIndexChanged();
        emitRowChanged(m_activeIndex, { ActiveRole });
    }

}

void EditorWorkspace::saveSession(int index)
{
    if (rejectIfBusy()) {
        return;
    }
    if (index < 0 || index >= static_cast<int>(m_sessions.size())) {
        return;
    }
    EditorSession* session = m_sessions[index].get();
    if (session->filePath().isEmpty() || hasPendingSavePath(session->filePath())) {
        return;
    }

    beginSave(session,
              session->createSaveSnapshot(),
              WorkspaceOperationType::Save);
}

void EditorWorkspace::saveActiveSession()
{
    saveSession(m_activeIndex);
}

void EditorWorkspace::saveSessionAs(int index, const QString& filePath)
{
    if (rejectIfBusy()) {
        return;
    }
    startSaveAs(index,
                filePath,
                WorkspaceOperationType::Save);
}

bool EditorWorkspace::startSaveAs(int index,
                                  const QString& filePath,
                                  WorkspaceOperationType operationType)
{
    if (index < 0 || index >= static_cast<int>(m_sessions.size()) || filePath.isEmpty()) {
        return false;
    }
    EditorSession* session = m_sessions[index].get();
    if (hasPendingSavePath(filePath) || hasPendingSaveForSession(session)) {
        return false;
    }
    if (hasSameDisplayNameOpened(filePath, session)) {
        emit errorOccurred(EditorErrorCode::FileAlreadyOpen);
        return false;
    }

    TextSnapshot snapshot = session->createSaveSnapshot();
    snapshot.filePath = filePath;
    beginSave(session, std::move(snapshot), operationType);
    return true;
}

void EditorWorkspace::saveActiveSessionAs(const QString& filePath)
{
    saveSessionAs(m_activeIndex, filePath);
}

void EditorWorkspace::cancelFileOperation()
{
    cancelFileOperations();
}

QObject* EditorWorkspace::sessionAt(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_sessions.size())) {
        return nullptr;
    }
    return m_sessions[index].get();
}

bool EditorWorkspace::beginFind()
{
    if (m_shuttingDown || m_taskManager.isBusy()) {
        emit errorOccurred(EditorErrorCode::TaskBusy);
        return false;
    }
    EditorSession* session =
        qobject_cast<EditorSession*>(
            activeSessionObject());
    if (!session) {
        return false;
    }
    return m_currentFindSession->bindTarget(
        session->findTarget());
}

bool EditorWorkspace::canLoadFile(
    const QString& filePath,
    const EditorSession* replacementTarget,
    bool addsSession)
{
    if (addsSession
        && static_cast<int>(m_sessions.size()) >= MaxSessionCount) {
        emit errorOccurred(EditorErrorCode::SessionLimitReached);
        return false;
    }

    if (hasSameDisplayNameOpened(filePath, replacementTarget)) {
        emit errorOccurred(EditorErrorCode::FileAlreadyOpen);
        return false;
    }

    return true;
}

bool EditorWorkspace::hasSameDisplayNameOpened(const QString& filePath, const EditorSession* excludedSession) const
{
    const QString displayName = QFileInfo(filePath).fileName();
    if (m_operation
        && m_operation->stage
            == WorkspaceOperation::Stage::Loading
        && QFileInfo(m_operation->taskFilePath).fileName()
            == displayName) {
        return true;
    }
    if (m_operation
        && m_operation->stage
            == WorkspaceOperation::Stage::Saving
        && m_operation->session != excludedSession
        && QFileInfo(m_operation->taskFilePath).fileName()
            == displayName) {
        return true;
    }

    for (const auto& session : m_sessions) {
        if (session.get() != excludedSession && session->fileName() == displayName) {
            return true;
        }
    }
    return false;
}

LoadedDocument EditorWorkspace::makeUntitledDocument()
{
    QString displayName;
    do {
        displayName = QStringLiteral("Untitled %1.nc")
                          .arg(m_nextUntitledNumber++);
    } while (std::any_of(
        m_sessions.begin(),
        m_sessions.end(),
        [&displayName](
            const std::unique_ptr<EditorSession>& session) {
            return session->fileName() == displayName;
        }));

    LoadedDocument document;
    document.displayName = displayName;
    return document;
}

std::unique_ptr<EditorSession> EditorWorkspace::createSession(
    LoadedDocument loaded)
{
    std::unique_ptr<EditorSession> session(
        new EditorSession(m_clipboard));
    EditorSession* rawSession = session.get();
    connectSession(rawSession);
    if (!session->initialize(std::move(loaded))) {
        return std::unique_ptr<EditorSession>();
    }
    return session;
}

void EditorWorkspace::connectSession(EditorSession* session)
{
    if (!session) {
        return;
    }
    EditorSession* rawSession = session;
    connect(rawSession, &EditorSession::dirtyChanged, this, [this, rawSession]() {
        const int row = indexOfSession(rawSession);
        if (row >= 0) {
            emitRowChanged(row, { DirtyRole });
        }
    });
    connect(rawSession, &EditorSession::filePathChanged, this, [this, rawSession]() {
        const int row = indexOfSession(rawSession);
        if (row >= 0) {
            emitRowChanged(row, { FileNameRole, FilePathRole });
        }
    });
    connect(rawSession, &EditorSession::errorOccurred, this, &EditorWorkspace::errorOccurred);
}

bool EditorWorkspace::appendSession(LoadedDocument loaded)
{
    if (static_cast<int>(m_sessions.size()) >= MaxSessionCount) {
        emit errorOccurred(EditorErrorCode::SessionLimitReached);
        return false;
    }
    std::unique_ptr<EditorSession> session =
        createSession(std::move(loaded));
    if (!session) {
        return false;
    }

    const int row = static_cast<int>(m_sessions.size());
    beginInsertRows(QModelIndex(), row, row);
    m_sessions.push_back(std::move(session));
    endInsertRows();
    emit sessionCountChanged();
    setActiveIndex(row);
    return true;
}

bool EditorWorkspace::replaceSession(
    EditorSession* target,
    LoadedDocument loaded)
{
    m_currentFindSession->end();
    const int row = indexOfSession(target);
    if (row < 0) {
        return false;
    }

    std::unique_ptr<EditorSession> replacement =
        createSession(std::move(loaded));
    if (!replacement) {
        return false;
    }

    std::unique_ptr<EditorSession> previous =
        std::move(m_sessions[row]);
    m_sessions[row] = std::move(replacement);
    previous->shutdown();
    previous.reset();

    emitRowChanged(
        row,
        { SessionRole,
          FileNameRole,
          FilePathRole,
          DirtyRole,
          ActiveRole });
    if (row == m_activeIndex) {
        emit activeIndexChanged();
    }
    updateSessionEnabled();
    return true;
}

void EditorWorkspace::beginLoad(
    const QString& filePath,
    EditorSession* replacementTarget)
{
    if (m_shuttingDown) {
        emit errorOccurred(EditorErrorCode::FileOperationBusy);
        return;
    }
    if (m_operation) {
        const bool continuesReplacement =
            m_operation->type
                == WorkspaceOperationType::ReplaceWithFile
            && m_operation->stage
                == WorkspaceOperation::Stage::AwaitingConfirmation
            && m_operation->session == replacementTarget
            && m_operation->requestedFilePath == filePath;
        if (!continuesReplacement) {
            emit errorOccurred(EditorErrorCode::FileOperationBusy);
            return;
        }
    } else {
        m_operation.reset(new WorkspaceOperation);
        m_operation->type = WorkspaceOperationType::OpenFile;
        m_operation->session = replacementTarget;
        m_operation->requestedFilePath = filePath;
    }

    const bool wasLoading = isLoading();
    m_operation->stage = WorkspaceOperation::Stage::Loading;
    m_operation->operationId = ++m_nextOperationId;
    m_operation->taskFilePath = filePath;
    m_operation->progress = 0.0;
    const int operationId =
        m_operation->operationId;
    if (wasLoading != isLoading()) {
        emit loadingChanged();
    }
    emit ioStateChanged();
    emit statusMessageChanged();
    const int taskId = m_taskManager.submit<LoadResult>(
        WorkspaceTaskType::Load,
        this,
        [filePath](TaskContext& context) {
            return DocumentIO::loadFile(filePath, &context);
        },
        [this, operationId](const LoadResult& result) {
            handleLoadFinished(operationId, result);
        });
    if (taskId < 0) {
        m_operation.reset();
        emit loadingChanged();
        emit ioStateChanged();
        emit statusMessageChanged();
        emit errorOccurred(EditorErrorCode::TaskBusy);
        return;
    }
    m_operation->taskId = taskId;
}

void EditorWorkspace::requestWorkspaceOperation(
    WorkspaceOperationType type,
    EditorSession* session,
    const QString& filePath)
{
    if (!session || indexOfSession(session) < 0) {
        return;
    }
    if (m_operation) {
        emit errorOccurred(EditorErrorCode::PendingConfirmationExists);
        return;
    }

    m_operation.reset(new WorkspaceOperation);
    m_operation->type = type;
    m_operation->stage =
        WorkspaceOperation::Stage::AwaitingConfirmation;
    m_operation->session = session;
    m_operation->requestedFilePath = filePath;

    const bool replacingUntitled =
        type == WorkspaceOperationType::ReplaceWithFile
        && session->filePath().isEmpty();
    if (!session->isDirty() && !replacingUntitled) {
        executeWorkspaceOperation();
        return;
    }

    QString actionDescription;
    switch (type) {
    case WorkspaceOperationType::ReplaceWithNewDocument:
        actionDescription = QStringLiteral("creating a new file");
        break;
    case WorkspaceOperationType::ReplaceWithFile:
        actionDescription = QStringLiteral("opening the selected file");
        break;
    case WorkspaceOperationType::CloseSession:
        actionDescription = QStringLiteral("closing the window");
        break;
    default:
        clearWorkspaceOperation();
        emit errorOccurred(EditorErrorCode::InternalError);
        return;
    }
    emit pendingSessionActionConfirmationRequested(
        session->fileName(),
        session->filePath().isEmpty(),
        actionDescription);
}

void EditorWorkspace::executeWorkspaceOperation()
{
    if (!m_operation
        || m_operation->stage
            != WorkspaceOperation::Stage::AwaitingConfirmation) {
        return;
    }

    const WorkspaceOperationType type = m_operation->type;
    EditorSession* session = m_operation->session.data();
    const QString requestedFilePath =
        m_operation->requestedFilePath;
    if (!session || indexOfSession(session) < 0) {
        clearWorkspaceOperation();
        return;
    }

    switch (type) {
    case WorkspaceOperationType::ReplaceWithNewDocument:
        clearWorkspaceOperation();
        replaceSession(session, makeUntitledDocument());
        break;
    case WorkspaceOperationType::ReplaceWithFile:
        beginLoad(requestedFilePath, session);
        break;
    case WorkspaceOperationType::CloseSession:
        clearWorkspaceOperation();
        removeSession(indexOfSession(session));
        break;
    default:
        clearWorkspaceOperation();
        emit errorOccurred(EditorErrorCode::InternalError);
        break;
    }
}

void EditorWorkspace::clearWorkspaceOperation()
{
    m_operation.reset();
}

void EditorWorkspace::beginSave(EditorSession* session,
                                TextSnapshot snapshot,
                                WorkspaceOperationType operationType)
{
    if (!session || snapshot.filePath.isEmpty() || hasPendingSavePath(snapshot.filePath)) {
        return;
    }
    if (m_shuttingDown) {
        emit errorOccurred(EditorErrorCode::FileOperationBusy);
        return;
    }
    if (m_operation) {
        const bool continuesOperation =
            operationType != WorkspaceOperationType::Save
            && m_operation->type == operationType
            && m_operation->stage
                == WorkspaceOperation::Stage::AwaitingConfirmation
            && m_operation->session == session;
        if (!continuesOperation) {
            emit errorOccurred(EditorErrorCode::FileOperationBusy);
            return;
        }
    } else {
        m_operation.reset(new WorkspaceOperation);
        m_operation->type = WorkspaceOperationType::Save;
        m_operation->session = session;
        m_operation->requestedFilePath = snapshot.filePath;
    }

    const bool wasLoading = isLoading();
    m_operation->stage = WorkspaceOperation::Stage::Saving;
    m_operation->operationId = ++m_nextOperationId;
    m_operation->taskFilePath = snapshot.filePath;
    m_operation->progress = 0.0;
    const int operationId =
        m_operation->operationId;
    if (wasLoading != isLoading()) {
        emit loadingChanged();
    }
    emit ioStateChanged();
    emit statusMessageChanged();
    const int taskId = m_taskManager.submit<SaveResult>(
        WorkspaceTaskType::Save,
        this,
        [snapshot](TaskContext& context) {
            return DocumentIO::saveFile(snapshot, &context);
        },
        [this, operationId](const SaveResult& result) {
            handleSaveFinished(operationId, result);
        });
    if (taskId < 0) {
        m_operation.reset();
        emit loadingChanged();
        emit ioStateChanged();
        emit statusMessageChanged();
        emit errorOccurred(EditorErrorCode::TaskBusy);
        return;
    }
    m_operation->taskId = taskId;
}

void EditorWorkspace::cancelFileOperations()
{
    if (isLoading()) {
        m_taskManager.cancel(
            m_operation->taskId);
    }
}

int EditorWorkspace::indexOfSession(EditorSession* session) const
{
    for (int i = 0; i < static_cast<int>(m_sessions.size()); ++i) {
        if (m_sessions[i].get() == session) {
            return i;
        }
    }
    return -1;
}

int EditorWorkspace::indexOfSessionByFilePath(
    const QString& filePath) const
{
    for (int i = 0; i < static_cast<int>(m_sessions.size()); ++i) {
        if (sameFilePath(
                m_sessions[i]->filePath(),
                filePath)) {
            return i;
        }
    }
    return -1;
}

QString EditorWorkspace::normalizeFilePath(
    const QString& filePath) const
{
    if (filePath.trimmed().isEmpty()) {
        return QString();
    }
    const QFileInfo info(filePath);
    QString normalized = info.canonicalFilePath();
    if (normalized.isEmpty()) {
        normalized = info.absoluteFilePath();
    }
    return QDir::cleanPath(
        QDir::fromNativeSeparators(normalized));
}

bool EditorWorkspace::sameFilePath(
    const QString& left,
    const QString& right) const
{
    if (left.isEmpty() || right.isEmpty()) {
        return false;
    }
    return QString::compare(
               normalizeFilePath(left),
               normalizeFilePath(right),
               Qt::CaseInsensitive)
        == 0;
}

void EditorWorkspace::recordRecentFile(
    const QString& filePath)
{
    const QString normalized =
        normalizeFilePath(filePath);
    if (normalized.isEmpty()) {
        return;
    }

    QStringList updated;
    updated.reserve(MaxRecentFileCount);
    updated.append(normalized);
    for (const QString& existing : m_recentFilePaths) {
        if (sameFilePath(existing, normalized)) {
            continue;
        }
        updated.append(existing);
        if (updated.size() >= MaxRecentFileCount) {
            break;
        }
    }
    if (updated == m_recentFilePaths) {
        return;
    }
    m_recentFilePaths = updated;
    emit recentFilePathsChanged();
}

void EditorWorkspace::removeRecentFile(
    const QString& filePath)
{
    QStringList updated;
    updated.reserve(m_recentFilePaths.size());
    for (const QString& existing : m_recentFilePaths) {
        if (!sameFilePath(existing, filePath)) {
            updated.append(existing);
        }
    }
    if (updated == m_recentFilePaths) {
        return;
    }
    m_recentFilePaths = updated;
    emit recentFilePathsChanged();
}

void EditorWorkspace::handleLoadFinished(int operationId, const LoadResult& result)
{
    if (!m_operation
        || m_operation->stage
            != WorkspaceOperation::Stage::Loading
        || m_operation->operationId != operationId) {
        return;
    }
    const bool wasLoading = isLoading();
    std::unique_ptr<WorkspaceOperation> completed =
        std::move(m_operation);
    EditorSession* replacementTarget =
        completed->session.data();
    if (wasLoading != isLoading()) {
        emit loadingChanged();
    }
    emit ioStateChanged();

    if (result.canceled) {
        return;
    }

    if (!result.success) {
        if (!QFileInfo(completed->taskFilePath).exists()) {
            removeRecentFile(completed->taskFilePath);
        }
        emit errorOccurred(result.error);
        return;
    }

    bool attached = false;
    if (completed->type
        == WorkspaceOperationType::ReplaceWithFile) {
        if (!replacementTarget
            || indexOfSession(replacementTarget) < 0) {
            emit errorOccurred(EditorErrorCode::TargetSessionMissing);
            return;
        }
        attached = replaceSession(
            replacementTarget,
            LoadedDocument(result.document));
    } else {
        attached = appendSession(
            LoadedDocument(result.document));
    }
    if (attached) {
        recordRecentFile(result.document.filePath);
    }
}

void EditorWorkspace::handleSaveFinished(int operationId, const SaveResult& result)
{
    if (!m_operation
        || m_operation->stage
            != WorkspaceOperation::Stage::Saving
        || m_operation->operationId != operationId) {
        return;
    }
    const bool wasLoading = isLoading();
    std::unique_ptr<WorkspaceOperation> completed =
        std::move(m_operation);
    EditorSession* targetSession = completed->session.data();
    const bool continuePendingAction =
        completed->type != WorkspaceOperationType::Save;
    if (wasLoading != isLoading()) {
        emit loadingChanged();
    }
    emit ioStateChanged();

    if (result.canceled) {
        return;
    }

    if (!result.success) {
        emit errorOccurred(result.error);
        return;
    }

    const bool savedAs =
        targetSession
        && !sameFilePath(
            targetSession->filePath(),
            result.filePath);
    const int row = indexOfSession(targetSession);
    bool savedCurrentContent = false;
    if (row >= 0
        && result.savedRevision <= targetSession->document()->revision()
        && result.savedRevision >= targetSession->document()->savedRevision()) {
        targetSession->setFilePath(result.filePath);
        targetSession->markSaved(result.savedRevision, result.savedContentStateId);
        emitRowChanged(row, { FileNameRole, FilePathRole, DirtyRole });
        savedCurrentContent =
            result.savedContentStateId
            == targetSession->document()->contentStateId();
        if (savedAs) {
            recordRecentFile(result.filePath);
        }
    }

    if (!continuePendingAction) {
        return;
    }
    if (!savedCurrentContent) {
        emit errorOccurred(EditorErrorCode::DocumentChangedDuringSave);
        return;
    }

    completed->stage =
        WorkspaceOperation::Stage::AwaitingConfirmation;
    completed->taskId = -1;
    completed->taskFilePath.clear();
    completed->progress = 0.0;
    m_operation = std::move(completed);
    executeWorkspaceOperation();
}

bool EditorWorkspace::hasPendingSaveForSession(const EditorSession* session) const
{
    return m_operation
        && m_operation->stage
            == WorkspaceOperation::Stage::Saving
        && m_operation->session == session;
}

bool EditorWorkspace::hasPendingSavePath(const QString& filePath) const
{
    return m_operation
        && m_operation->stage
            == WorkspaceOperation::Stage::Saving
        && m_operation->taskFilePath == filePath;
}

void EditorWorkspace::emitRowChanged(int row, const QVector<int>& roles)
{
    if (row < 0 || row >= static_cast<int>(m_sessions.size())) {
        return;
    }
    const QModelIndex modelIndex = index(row, 0);
    emit dataChanged(modelIndex, modelIndex, roles);
}

void EditorWorkspace::updateSessionEnabled()
{
    const bool documentInteractionEnabled = !m_shuttingDown
        && !m_taskManager.isBusy();
    for (int i = 0; i < static_cast<int>(m_sessions.size()); ++i) {
        m_sessions[i]->setEnabled(i == m_activeIndex
                                  && documentInteractionEnabled);
    }
}

bool EditorWorkspace::rejectIfBusy()
{
    if (!m_taskManager.isBusy()) {
        return false;
    }
    emit errorOccurred(EditorErrorCode::TaskBusy);
    return true;
}

void EditorWorkspace::showStatusMessage(const QString& message)
{
    if (message.isEmpty()) {
        return;
    }
    m_transientStatusMessage = message;
    m_statusTimer.start();
    emit statusMessageChanged();
}
