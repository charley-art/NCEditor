#include "session/EditorSession.h"

#include "async/AsyncTaskService.h"
#include "document/DocumentModel.h"
#include "document/StorageCompactionCandidate.h"
#include "tasks/WorkspaceTaskGate.h"

namespace {

constexpr int MaximumCompactionCandidateLength = 4 * 1024 * 1024;

MaterializedStorageCompactionCandidate materializeStorageCompactionCandidate(
    PreparedStorageCompactionCandidate candidate,
    const std::shared_ptr<std::atomic_bool>& cancelFlag)
{
    MaterializedStorageCompactionCandidate result;
    result.offset = candidate.offset;
    result.length = candidate.length;
    result.expectedDocumentRevision = candidate.expectedDocumentRevision;
    result.expectedStorageGeneration = candidate.expectedStorageGeneration;
    if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
        result.canceled = true;
        return result;
    }

    result.text = candidate.source.toString();
    result.canceled = cancelFlag
        && cancelFlag->load(std::memory_order_relaxed);
    if (result.canceled) {
        result.text.clear();
    }
    return result;
}

}

void EditorSession::considerStorageCompaction()
{
    if (m_shuttingDown || !m_async || !m_document) {
        return;
    }
    m_storageCompactionPending = m_document->storageCompactionRecommended();
    scheduleStorageCompaction();
}

void EditorSession::scheduleStorageCompaction()
{
    if (m_shuttingDown || !m_async || m_storageCompactionRunning
        || !m_storageCompactionPending) {
        return;
    }
    m_storageCompactionTimer.start();
}

void EditorSession::startStorageCompaction()
{
    if (m_shuttingDown || !m_async || !m_document
        || m_storageCompactionRunning || !m_storageCompactionPending) {
        return;
    }
    if (!m_document->storageCompactionRecommended()) {
        m_storageCompactionPending = false;
        return;
    }

    PreparedStorageCompactionCandidate candidate =
        m_document->selectStorageCompactionCandidate(
            MaximumCompactionCandidateLength);
    if (!candidate.isValid()) {
        m_storageCompactionPending = false;
        return;
    }

    if (m_taskGate) {
        HeavyTaskToken token = m_taskGate->tryAcquire(
            this, HeavyTaskType::Compaction);
        if (!token.isValid()) {
            scheduleStorageCompaction();
            return;
        }
        m_storageCompactionTaskToken =
            std::make_shared<HeavyTaskToken>(std::move(token));
    }

    m_storageCompactionCancelFlag =
        std::make_shared<std::atomic_bool>(false);
    m_storageCompactionRunning = true;
    m_storageCompactionPending = false;

    const auto cancelFlag = m_storageCompactionCancelFlag;
    const auto taskToken = m_storageCompactionTaskToken;
    const int taskId = m_async->submit<MaterializedStorageCompactionCandidate>(
        QStringLiteral("storage-compaction-candidate"),
        [candidate = std::move(candidate), cancelFlag, taskToken]() mutable {
            Q_UNUSED(taskToken);
            return materializeStorageCompactionCandidate(
                std::move(candidate), cancelFlag);
        },
        this,
        [this](const MaterializedStorageCompactionCandidate& result) {
            const bool committed = !m_shuttingDown
                && m_document
                && !result.canceled
                && m_storageCompactionRunning
                && m_document->commitStorageCompactionCandidate(result);
            finishStorageCompaction(committed);
        });
    if (taskId < 0) {
        finishStorageCompaction(false);
    }
}

void EditorSession::cancelStorageCompaction()
{
    m_storageCompactionTimer.stop();
    if (m_storageCompactionCancelFlag) {
        m_storageCompactionCancelFlag->store(true, std::memory_order_relaxed);
    }
}

void EditorSession::finishStorageCompaction(bool completed)
{
    Q_UNUSED(completed);
    if (!m_storageCompactionRunning) {
        return;
    }

    m_storageCompactionRunning = false;
    m_storageCompactionCancelFlag.reset();
    m_storageCompactionTaskToken.reset();
    m_storageCompactionPending = !m_shuttingDown
        && m_document
        && m_document->storageCompactionRecommended();
    scheduleStorageCompaction();
}
