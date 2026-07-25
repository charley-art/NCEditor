#pragma once

#include <QString>

struct ChangeSet {
    int offset = 0;
    int removedLength = 0;
    QString removedText;
    QString insertedText;
    int revision = 0;
    int firstAffectedLine = 0;
    int lastAffectedLine = 0;
    int lineDelta = 0;
    bool lineStructureChanged = false;
};
