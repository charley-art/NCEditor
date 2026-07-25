#pragma once

#include "io/LoadedDocument.h"

#include <QString>

struct LoadResult {
    bool success = false;
    bool canceled = false;
    LoadedDocument document;
    QString errorMessage;
};
