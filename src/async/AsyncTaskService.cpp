#include "async/AsyncTaskService.h"

AsyncTaskService::AsyncTaskService(QObject* parent)
    : QObject(parent)
{
    m_taskPool.setMaxThreadCount(1);
}

AsyncTaskService::~AsyncTaskService()
{
    shutdownAndWait();
}

void AsyncTaskService::shutdownAndWait()
{
    if (m_shuttingDown) {
        return;
    }
    m_shuttingDown = true;
    m_taskPool.clear();
    m_taskPool.waitForDone();
}
