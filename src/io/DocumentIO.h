#pragma once

#include "io/LoadResult.h"
#include "io/SaveResult.h"
#include "io/TextSnapshot.h"

#include <QObject>
#include <QHash>

#include <atomic>
#include <memory>

class AsyncTaskService;

class DocumentIO : public QObject {
    Q_OBJECT

public:
    explicit DocumentIO(AsyncTaskService* async, QObject* parent = nullptr);
    ~DocumentIO() override;

    static LoadResult loadFileSync(const QString& filePath);
    static SaveResult saveFileSync(const TextSnapshot& snapshot);

    void loadFileAsync(int operationId,
                       const QString& filePath);
    void saveFileAsync(int operationId, const TextSnapshot& snapshot);
    void cancelOperation(int operationId);
    void cancelAllLoads();
    void cancelAllSaves();

signals:
    void loadOperationFinished(int operationId, const LoadResult& result);
    void saveOperationFinished(int operationId, const SaveResult& result);
    void loadOperationProgress(int operationId, qreal progress);
    void saveOperationProgress(int operationId, qreal progress);

private:
    AsyncTaskService* m_async = nullptr;
    QHash<int, std::shared_ptr<std::atomic_bool>> m_loadCancelFlags;
    QHash<int, std::shared_ptr<std::atomic_bool>> m_saveCancelFlags;
};
