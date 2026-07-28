#pragma once

#include "editing/EditorError.h"

#include <QFutureWatcher>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrent>

#include <atomic>
#include <functional>
#include <memory>

enum class WorkspaceTaskType {
    Load,
    Save,
    Search,
    Compaction
};

Q_DECLARE_METATYPE(WorkspaceTaskType)

struct WorkspaceTaskControl;

class TaskContext {
public:
    bool isCanceled() const;
    void reportProgress(qreal progress) const;

private:
    explicit TaskContext(
        const std::shared_ptr<WorkspaceTaskControl>& control);

    std::shared_ptr<WorkspaceTaskControl> m_control;

    friend class WorkspaceTaskManager;
};

class WorkspaceTaskManager : public QObject {
    Q_OBJECT

public:
    explicit WorkspaceTaskManager(QObject* parent = nullptr);
    ~WorkspaceTaskManager() override;

    template<typename Result, typename Function, typename Callback>
    int submit(WorkspaceTaskType type,
               QObject* owner,
               Function work,
               Callback completion)
    {
        const std::shared_ptr<WorkspaceTaskControl> control =
            beginTask(type, owner);
        if (!control) {
            return -1;
        }

        const int taskId = taskIdFor(control);
        QFutureWatcher<Result>* watcher =
            new QFutureWatcher<Result>(this);
        QPointer<QObject> ownerGuard(owner);
        connect(watcher,
                &QFutureWatcher<Result>::finished,
                watcher,
                [this,
                 watcher,
                 taskId,
                 ownerGuard,
                 completion]() {
            const Result result = watcher->result();
            finishTask(taskId);
            watcher->deleteLater();
            if (ownerGuard) {
                completion(result);
            }
        });

        watcher->setFuture(QtConcurrent::run(
            &m_pool,
            [control, work]() {
                TaskContext context(control);
                return work(context);
            }));
        return taskId;
    }

    void cancel(int taskId);
    void cancelByOwner(QObject* owner);
    void cancelAll();
    void shutdownAndWait();

    bool isBusy() const;
    int activeTaskCount() const;
    int peakTaskCount() const;
    int submittedTaskCount() const;
    int threadLimit() const;

signals:
    void taskStarted(int taskId, WorkspaceTaskType type);
    void taskProgress(int taskId, qreal progress);
    void taskFinished(int taskId, WorkspaceTaskType type);
    void taskRejected(WorkspaceTaskType type, EditorErrorCode error);
    void busyChanged();

private:
    std::shared_ptr<WorkspaceTaskControl> beginTask(
        WorkspaceTaskType type,
        QObject* owner);
    int taskIdFor(
        const std::shared_ptr<WorkspaceTaskControl>& control) const;
    void postProgress(int taskId, qreal progress);
    void publishProgress(int taskId, qreal progress);
    void finishTask(int taskId);

private:
    QThreadPool m_pool;
    QHash<int, std::shared_ptr<WorkspaceTaskControl>> m_tasks;
    int m_nextTaskId = 0;
    int m_peakTaskCount = 0;
    bool m_shuttingDown = false;

    friend class TaskContext;
};
