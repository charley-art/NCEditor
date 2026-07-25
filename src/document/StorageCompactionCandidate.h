#pragma once

#include "document/TextSlice.h"

#include <QString>
#include <QtGlobal>

struct PreparedStorageCompactionCandidate {
    TextSlice source;
    int offset = 0;
    int length = 0;
    int expectedDocumentRevision = -1;
    quint64 expectedStorageGeneration = 0;

    bool isValid() const
    {
        return offset >= 0 && length > 0 && source.length() == length;
    }
};

struct MaterializedStorageCompactionCandidate {
    QString text;
    int offset = 0;
    int length = 0;
    int expectedDocumentRevision = -1;
    quint64 expectedStorageGeneration = 0;
    bool canceled = false;
};
