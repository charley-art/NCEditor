#pragma once

#include <QString>

struct SaveResult {
    bool success = false;
    bool canceled = false;
    QString filePath;
    int savedRevision = -1;
    int savedContentStateId = -1;
    QString errorMessage;
};
