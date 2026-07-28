#pragma once

#include "io/DocumentTransfer.h"

class TaskContext;

class DocumentIO {
public:
    static LoadResult loadFile(
        const QString& filePath,
        TaskContext* context = nullptr);
    static SaveResult saveFile(
        const TextSnapshot& snapshot,
        TaskContext* context = nullptr);

    static LoadResult loadFileSync(const QString& filePath);
    static SaveResult saveFileSync(const TextSnapshot& snapshot);
};
