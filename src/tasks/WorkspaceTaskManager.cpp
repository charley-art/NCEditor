#include "tasks/WorkspaceTaskManager.h"

#include <QMetaObject>

#include <algorithm>

struct WorkspaceTaskControl {
    WorkspaceTaskManager* manager = nullptr;
    QPointer<QObject> owner;
    QMetaObject::Connection ownerDestroyedConnection;
    std::atomic_bool canceled{false};
    WorkspaceTaskType type = WorkspaceTaskType::Load;
    int taskId = -1;
    int lastProgressPercent = -1;
};

TaskContext::TaskContext(
    const std::shared_ptr<WorkspaceTaskControl>& control)
    : m_control(control)
{
}

bool TaskContext::isCanceled() const
{
    return m_control
        && m_control->canceled.load(std::memory_order_relaxed);
}

void TaskContext::reportProgress(qreal progress) const
{
    if (!m_control || !m_control->manager) {
        return;
    }
    m_control->manager->postProgress(
        m_control->taskId, progress);
}

WorkspaceTaskManager::WorkspaceTaskManager(QObject* parent)
    : QObject(parent)
{
    qRegisterMetaType<EditorErrorCode>("EditorErrorCode");
    qRegisterMetaType<WorkspaceTaskType>("WorkspaceTaskType");
    m_pool.setMaxThreadCount(1);
}

WorkspaceTaskManager::~WorkspaceTaskManager()
{
    shutdownAndWait();
}

void WorkspaceTaskManager::cancel(int taskId)
{
    const std::shared_ptr<WorkspaceTaskControl> control =
        m_tasks.value(taskId);
    if (control) {
        control->canceled.store(true, std::memory_order_relaxed);
    }
}

void WorkspaceTaskManager::cancelByOwner(QObject* owner)
{
    if (!owner) {
        return;
    }
    for (auto it = m_tasks.cbegin(); it != m_tasks.cend(); ++it) {
        if (it.value() && it.value()->owner == owner) {
            it.value()->canceled.store(
                true, std::memory_order_relaxed);
        }
    }
}

void WorkspaceTaskManager::cancelAll()
{
    for (auto it = m_tasks.cbegin(); it != m_tasks.cend(); ++it) {
        if (it.value()) {
            it.value()->canceled.store(
                true, std::memory_order_relaxed);
        }
    }
}

void WorkspaceTaskManager::shutdownAndWait()
{
    if (m_shuttingDown) {
        return;
    }
    m_shuttingDown = true;
    cancelAll();
    m_pool.waitForDone();
}

bool WorkspaceTaskManager::isBusy() const
{
    return !m_tasks.isEmpty();
}

int WorkspaceTaskManager::activeTaskCount() const
{
    return m_tasks.size();
}

int WorkspaceTaskManager::peakTaskCount() const
{
    return m_peakTaskCount;
}

int WorkspaceTaskManager::submittedTaskCount() const
{
    return m_nextTaskId;
}

int WorkspaceTaskManager::threadLimit() const
{
    return m_pool.maxThreadCount();
}

std::shared_ptr<WorkspaceTaskControl>
WorkspaceTaskManager::beginTask(
    WorkspaceTaskType type,
    QObject* owner)
{
    if (m_shuttingDown) {
        emit taskRejected(
            type, EditorErrorCode::TaskServiceStopped);
        return std::shared_ptr<WorkspaceTaskControl>();
    }
    if (!owner) {
        emit taskRejected(type, EditorErrorCode::InternalError);
        return std::shared_ptr<WorkspaceTaskControl>();
    }
    if (!m_tasks.isEmpty()) {
        emit taskRejected(type, EditorErrorCode::TaskBusy);
        return std::shared_ptr<WorkspaceTaskControl>();
    }

    const bool wasBusy = isBusy();
    std::shared_ptr<WorkspaceTaskControl> control(
        new WorkspaceTaskControl);
    control->manager = this;
    control->owner = owner;
    control->type = type;
    control->taskId = ++m_nextTaskId;
    m_tasks.insert(control->taskId, control);
    m_peakTaskCount = std::max(
        m_peakTaskCount, m_tasks.size());

    control->ownerDestroyedConnection =
        connect(owner, &QObject::destroyed, this,
                [this, taskId = control->taskId]() {
        cancel(taskId);
    });

    if (wasBusy != isBusy()) {
        emit busyChanged();
    }
    emit taskStarted(control->taskId, type);
    return control;
}

int WorkspaceTaskManager::taskIdFor(
    const std::shared_ptr<WorkspaceTaskControl>& control) const
{
    return control ? control->taskId : -1;
}

void WorkspaceTaskManager::postProgress(
    int taskId,
    qreal progress)
{
    QMetaObject::invokeMethod(
        this,
        [this, taskId, progress]() {
            publishProgress(taskId, progress);
        },
        Qt::QueuedConnection);
}

void WorkspaceTaskManager::publishProgress(
    int taskId,
    qreal progress)
{
    const std::shared_ptr<WorkspaceTaskControl> control =
        m_tasks.value(taskId);
    if (!control) {
        return;
    }
    progress = std::max<qreal>(
        0.0, std::min<qreal>(1.0, progress));
    const int percent = static_cast<int>(progress * 100.0);
    if (percent == control->lastProgressPercent) {
        return;
    }
    control->lastProgressPercent = percent;
    emit taskProgress(taskId, progress);
}

void WorkspaceTaskManager::finishTask(int taskId)
{
    const std::shared_ptr<WorkspaceTaskControl> control =
        m_tasks.take(taskId);
    if (!control) {
        return;
    }
    QObject::disconnect(control->ownerDestroyedConnection);
    control->manager = nullptr;
    emit taskFinished(taskId, control->type);
    if (m_tasks.isEmpty()) {
        emit busyChanged();
    }
}
