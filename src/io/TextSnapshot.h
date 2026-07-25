#pragma once

#include "document/PersistentRope.h"

#include <QString>

struct TextSnapshot {
    QString filePath;
    PersistentRope::Snapshot content;
    QString encoding = QStringLiteral("UTF-8");
    QString lineEnding = QStringLiteral("\n");
    int revision = 0;
    int contentStateId = 0;
};
