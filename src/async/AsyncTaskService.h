#pragma once

#include <QFutureWatcher>
#include <QObject>
#include <QPointer>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrent>

#include <functional>
#include <algorithm>

class AsyncTaskService : public QObject {
    Q_OBJECT

public:
    explicit AsyncTaskService(QObject* parent = nullptr);
    ~AsyncTaskService() override;

    int activeTaskCount() const { return m_activeTaskCount; }
    int peakTaskCount() const { return m_peakTaskCount; }
    int submittedTaskCount() const { return m_nextTaskId; }
    int ioThreadLimit() const { return m_taskPool.maxThreadCount(); }
    int backgroundThreadLimit() const { return m_taskPool.maxThreadCount(); }
    int maintenanceThreadLimit() const { return m_taskPool.maxThreadCount(); }
    void shutdownAndWait();

    template <typename Result, typename Function, typename Receiver, typename Callback>
    int submit(const QString& taskType, Function function, Receiver* receiver, Callback callback)
    {
        if (m_shuttingDown) {
            return -1;
        }

        const int taskId = ++m_nextTaskId;
        ++m_activeTaskCount;
        m_peakTaskCount = std::max(m_peakTaskCount, m_activeTaskCount);
        auto* watcher = new QFutureWatcher<Result>(this);
        QPointer<Receiver> receiverGuard(receiver);

        connect(watcher, &QFutureWatcher<Result>::finished, watcher, [watcher, receiverGuard, callback]() {
            const Result result = watcher->result();
            auto* service = qobject_cast<AsyncTaskService*>(watcher->parent());
            if (service) {
                service->m_activeTaskCount = std::max(0, service->m_activeTaskCount - 1);
            }
            watcher->deleteLater();
            if (!receiverGuard) {
                return;
            }
            callback(result);
        });

        Q_UNUSED(taskType);
        watcher->setFuture(QtConcurrent::run(&m_taskPool, function));
        return taskId;
    }

private:
    int m_nextTaskId = 0;
    int m_activeTaskCount = 0;
    int m_peakTaskCount = 0;
    bool m_shuttingDown = false;
    QThreadPool m_taskPool;
};
