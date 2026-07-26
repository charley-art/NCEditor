#include "workspace/EditorWorkspace.h"

#include "document/DocumentModel.h"
#include "session/EditorSession.h"

#include <QFileInfo>

#include <algorithm>

EditorWorkspace::EditorWorkspace(QObject* parent)
    : QAbstractListModel(parent)
    , m_documentIO(&m_asyncTaskService)
{
    connect(&m_taskGate, &WorkspaceTaskGate::busyChanged, this, [this]() {
        updateSessionEnabled();
        emit enabledChanged();
        emit statusMessageChanged();
    });
    connect(&m_documentIO, &DocumentIO::loadOperationFinished,
            this, &EditorWorkspace::handleLoadFinished);
    connect(&m_documentIO, &DocumentIO::saveOperationFinished,
            this, &EditorWorkspace::handleSaveFinished);
    connect(&m_documentIO, &DocumentIO::loadOperationProgress, this,
            [this](int operationId, qreal progress) {
        if (m_pendingFileOperation
            && m_pendingFileOperation->kind == FileOperationKind::Load
            && m_pendingFileOperation->operationId == operationId) {
            m_pendingFileOperation->progress = std::max<qreal>(
                0.0, std::min<qreal>(1.0, progress));
            emit ioStateChanged();
            emit statusMessageChanged();
        }
    });
    connect(&m_documentIO, &DocumentIO::saveOperationProgress, this,
            [this](int operationId, qreal progress) {
        if (m_pendingFileOperation
            && m_pendingFileOperation->kind == FileOperationKind::Save
            && m_pendingFileOperation->operationId == operationId) {
            m_pendingFileOperation->progress = std::max<qreal>(
                0.0, std::min<qreal>(1.0, progress));
            emit ioStateChanged();
            emit statusMessageChanged();
        }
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
    connect(this, &EditorWorkspace::errorOccurred,
            this, &EditorWorkspace::showStatusMessage);
}

EditorWorkspace::~EditorWorkspace()
{
    m_shuttingDown = true;
    cancelFileOperations();
    for (const auto& session : m_sessions) {
        session->shutdown();
    }
    m_asyncTaskService.shutdownAndWait();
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
    return static_cast<bool>(m_pendingFileOperation);
}

bool EditorWorkspace::isEnabled() const
{
    return !m_taskGate.isBusy() && !m_shuttingDown;
}

qreal EditorWorkspace::ioProgress() const
{
    return m_pendingFileOperation
        ? m_pendingFileOperation->progress : 0.0;
}

QString EditorWorkspace::ioStatus() const
{
    if (m_pendingFileOperation
        && m_pendingFileOperation->kind == FileOperationKind::Load) {
        return QStringLiteral("Loading %1%").arg(static_cast<int>(ioProgress() * 100.0));
    }
    if (m_pendingFileOperation
        && m_pendingFileOperation->kind == FileOperationKind::Save) {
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
    if (m_pendingFileOperation) {
        return ioStatus();
    }
    switch (m_taskGate.activeType()) {
    case HeavyTaskType::Search:
        return QStringLiteral("Searching...");
    default:
        return m_transientStatusMessage;
    }
}

void EditorWorkspace::openFile(const QString& filePath)
{
    if (filePath.isEmpty()) {
        emit errorOccurred(QStringLiteral("No file selected."));
        return;
    }

    if (!canOpenFile(filePath)) {
        return;
    }

    HeavyTaskToken taskToken = m_taskGate.tryAcquire(this, HeavyTaskType::Load);
    if (!taskToken.isValid()) {
        emit errorOccurred(QStringLiteral("Another time-consuming task is running."));
        return;
    }

    const bool wasLoading = isLoading();
    const int operationId = startLoad(filePath);
    if (operationId < 0) {
        emit errorOccurred(QStringLiteral("Unable to start file load."));
        return;
    }
    Q_ASSERT(!m_pendingFileOperation);
    std::unique_ptr<PendingFileOperation> pending(
        new PendingFileOperation);
    pending->kind = FileOperationKind::Load;
    pending->operationId = operationId;
    pending->filePath = filePath;
    pending->taskToken = std::move(taskToken);
    m_pendingFileOperation = std::move(pending);
    if (wasLoading != isLoading()) {
        emit loadingChanged();
    }
    emit ioStateChanged();
    emit statusMessageChanged();
}

void EditorWorkspace::createNewDocument()
{
    if (rejectIfBusy()) {
        return;
    }
    const int pendingLoads = m_pendingFileOperation
            && m_pendingFileOperation->kind == FileOperationKind::Load
        ? 1 : 0;
    if (static_cast<int>(m_sessions.size()) + pendingLoads
        >= MaxSessionCount) {
        emit errorOccurred(QStringLiteral("At most 4 editor windows can be open."));
        return;
    }

    QString displayName;
    do {
        displayName = QStringLiteral("Untitled %1.nc").arg(m_nextUntitledNumber++);
    } while (std::any_of(m_sessions.begin(), m_sessions.end(), [&displayName](const auto& session) {
        return session->fileName() == displayName;
    }));

    LoadedDocument document;
    document.displayName = displayName;
    appendSession(std::move(document));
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
        emit closeConfirmationRequested(index, session->fileName(), session->filePath().isEmpty());
        return;
    }
    removeSession(index);
}

void EditorWorkspace::discardAndCloseSession(int index)
{
    if (rejectIfBusy()) {
        return;
    }
    removeSession(index);
}

void EditorWorkspace::saveAndCloseSession(int index)
{
    if (rejectIfBusy()) {
        return;
    }
    if (index < 0 || index >= static_cast<int>(m_sessions.size())) {
        return;
    }
    EditorSession* session = m_sessions[index].get();
    if (!session->isDirty()) {
        removeSession(index);
        return;
    }
    if (session->filePath().isEmpty()) {
        emit closeConfirmationRequested(index, session->fileName(), true);
        return;
    }
    if (hasPendingSaveForSession(session)) {
        m_pendingFileOperation->completionAction =
            SaveCompletionAction::CloseSession;
        return;
    }
    beginSave(session,
              session->createSaveSnapshot(),
              SaveCompletionAction::CloseSession);
}

void EditorWorkspace::saveSessionAsAndClose(int index, const QString& filePath)
{
    if (rejectIfBusy()) {
        return;
    }
    startSaveAs(index, filePath, SaveCompletionAction::CloseSession);
}

void EditorWorkspace::removeSession(int index)
{
    if (index < 0 || index >= static_cast<int>(m_sessions.size())) {
        return;
    }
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

    beginSave(session, session->createSaveSnapshot());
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
    startSaveAs(index, filePath);
}

bool EditorWorkspace::startSaveAs(int index,
                                  const QString& filePath,
                                  SaveCompletionAction completionAction)
{
    if (index < 0 || index >= static_cast<int>(m_sessions.size()) || filePath.isEmpty()) {
        return false;
    }
    EditorSession* session = m_sessions[index].get();
    if (hasPendingSavePath(filePath) || hasPendingSaveForSession(session)) {
        return false;
    }
    if (hasSameDisplayNameOpened(filePath, session)) {
        emit errorOccurred(QStringLiteral("A file with the same name is already open."));
        return false;
    }

    TextSnapshot snapshot = session->createSaveSnapshot();
    snapshot.filePath = filePath;
    beginSave(session, std::move(snapshot), completionAction);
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

bool EditorWorkspace::canOpenFile(const QString& filePath) const
{
    const int pendingLoads = m_pendingFileOperation
            && m_pendingFileOperation->kind == FileOperationKind::Load
        ? 1 : 0;
    if (static_cast<int>(m_sessions.size()) + pendingLoads
        >= MaxSessionCount) {
        emit const_cast<EditorWorkspace*>(this)->errorOccurred(QStringLiteral("At most 4 editor windows can be open."));
        return false;
    }

    if (hasSameDisplayNameOpened(filePath)) {
        emit const_cast<EditorWorkspace*>(this)->errorOccurred(QStringLiteral("A file with the same name is already open."));
        return false;
    }

    return true;
}

bool EditorWorkspace::hasSameDisplayNameOpened(const QString& filePath, const EditorSession* excludedSession) const
{
    const QString displayName = QFileInfo(filePath).fileName();
    if (m_pendingFileOperation
        && m_pendingFileOperation->kind == FileOperationKind::Load
        && QFileInfo(m_pendingFileOperation->filePath).fileName()
            == displayName) {
        return true;
    }
    if (m_pendingFileOperation
        && m_pendingFileOperation->kind == FileOperationKind::Save
        && m_pendingFileOperation->session != excludedSession
        && QFileInfo(m_pendingFileOperation->filePath).fileName()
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

void EditorWorkspace::appendSession(LoadedDocument loaded)
{
    const int row = static_cast<int>(m_sessions.size());
    std::unique_ptr<EditorSession> session(
        new EditorSession(m_asyncTaskService,
                          m_taskGate,
                          m_clipboard));
    EditorSession* rawSession = session.get();
    if (!session->initialize(std::move(loaded))) {
        return;
    }
    beginInsertRows(QModelIndex(), row, row);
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
    m_sessions.push_back(std::move(session));
    endInsertRows();
    emit sessionCountChanged();
    setActiveIndex(row);
}

void EditorWorkspace::beginSave(EditorSession* session,
                                TextSnapshot snapshot,
                                SaveCompletionAction completionAction)
{
    if (!session || snapshot.filePath.isEmpty() || hasPendingSavePath(snapshot.filePath)) {
        return;
    }
    HeavyTaskToken taskToken = m_taskGate.tryAcquire(session, HeavyTaskType::Save);
    if (!taskToken.isValid()) {
        emit errorOccurred(QStringLiteral("Another time-consuming task is running."));
        return;
    }
    const bool wasLoading = isLoading();
    const int operationId = startSave(snapshot);
    if (operationId < 0) {
        emit errorOccurred(QStringLiteral("Unable to start file save."));
        return;
    }
    Q_ASSERT(!m_pendingFileOperation);
    std::unique_ptr<PendingFileOperation> pending(
        new PendingFileOperation);
    pending->kind = FileOperationKind::Save;
    pending->operationId = operationId;
    pending->filePath = snapshot.filePath;
    pending->taskToken = std::move(taskToken);
    pending->session = session;
    pending->completionAction = completionAction;
    m_pendingFileOperation = std::move(pending);
    if (wasLoading != isLoading()) {
        emit loadingChanged();
    }
    emit ioStateChanged();
}

int EditorWorkspace::startLoad(const QString& filePath)
{
    if (m_shuttingDown || filePath.isEmpty()) {
        return -1;
    }
    const int operationId = ++m_nextOperationId;
    m_documentIO.loadFileAsync(operationId, filePath);
    return operationId;
}

int EditorWorkspace::startSave(const TextSnapshot& snapshot)
{
    if (m_shuttingDown || snapshot.filePath.isEmpty()) {
        return -1;
    }
    const int operationId = ++m_nextOperationId;
    m_documentIO.saveFileAsync(operationId, snapshot);
    return operationId;
}

void EditorWorkspace::cancelFileOperations()
{
    m_documentIO.cancelAllLoads();
    m_documentIO.cancelAllSaves();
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

void EditorWorkspace::handleLoadFinished(int operationId, const LoadResult& result)
{
    if (!m_pendingFileOperation
        || m_pendingFileOperation->kind != FileOperationKind::Load
        || m_pendingFileOperation->operationId != operationId) {
        return;
    }
    const bool wasLoading = isLoading();
    std::unique_ptr<PendingFileOperation> pending =
        std::move(m_pendingFileOperation);
    if (wasLoading != isLoading()) {
        emit loadingChanged();
    }
    emit ioStateChanged();

    if (result.canceled) {
        return;
    }

    if (!result.success) {
        emit errorOccurred(result.errorMessage);
        return;
    }

    appendSession(LoadedDocument(result.document));
}

void EditorWorkspace::handleSaveFinished(int operationId, const SaveResult& result)
{
    if (!m_pendingFileOperation
        || m_pendingFileOperation->kind != FileOperationKind::Save
        || m_pendingFileOperation->operationId != operationId) {
        return;
    }
    const bool wasLoading = isLoading();
    std::unique_ptr<PendingFileOperation> pending =
        std::move(m_pendingFileOperation);
    EditorSession* targetSession = pending->session.data();
    if (wasLoading != isLoading()) {
        emit loadingChanged();
    }
    emit ioStateChanged();

    if (result.canceled) {
        return;
    }

    if (!result.success) {
        emit errorOccurred(result.errorMessage);
        return;
    }

    const int row = indexOfSession(targetSession);
    if (row >= 0
        && result.savedRevision <= targetSession->document()->revision()
        && result.savedRevision >= targetSession->document()->savedRevision()) {
        targetSession->setFilePath(result.filePath);
        targetSession->markSaved(result.savedRevision, result.savedContentStateId);
        emitRowChanged(row, { FileNameRole, FilePathRole, DirtyRole });
        const bool closeRequested = pending->completionAction
            == SaveCompletionAction::CloseSession;
        if (closeRequested
            && result.savedContentStateId == targetSession->document()->contentStateId()) {
            removeSession(row);
        }
    }
}

bool EditorWorkspace::hasPendingSaveForSession(const EditorSession* session) const
{
    return m_pendingFileOperation
        && m_pendingFileOperation->kind == FileOperationKind::Save
        && m_pendingFileOperation->session == session;
}

bool EditorWorkspace::hasPendingSavePath(const QString& filePath) const
{
    return m_pendingFileOperation
        && m_pendingFileOperation->kind == FileOperationKind::Save
        && m_pendingFileOperation->filePath == filePath;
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
        && !m_taskGate.isBusy();
    for (int i = 0; i < static_cast<int>(m_sessions.size()); ++i) {
        m_sessions[i]->setEnabled(i == m_activeIndex
                                  && documentInteractionEnabled);
    }
}

bool EditorWorkspace::rejectIfBusy()
{
    if (!m_taskGate.isBusy()) {
        return false;
    }
    emit errorOccurred(QStringLiteral("Another time-consuming task is running."));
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
