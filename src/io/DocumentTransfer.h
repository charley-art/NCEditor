#pragma once

#include "document/PersistentRope.h"
#include "editing/EditorError.h"

#include <QString>
#include <QVector>

struct LoadedDocument {
    QString filePath;
    QString displayName;
    QVector<QString> chunks;
    QString encoding = QStringLiteral("UTF-8");
    QString lineEnding = QStringLiteral("\n");
};

struct TextSnapshot {
    QString filePath;
    PersistentRope::Snapshot content;
    QString encoding = QStringLiteral("UTF-8");
    QString lineEnding = QStringLiteral("\n");
    int revision = 0;
    int contentStateId = 0;
};

struct LoadResult {
    bool success = false;
    bool canceled = false;
    LoadedDocument document;
    EditorErrorCode error = EditorErrorCode::None;
};

struct SaveResult {
    bool success = false;
    bool canceled = false;
    QString filePath;
    int savedRevision = -1;
    int savedContentStateId = -1;
    EditorErrorCode error = EditorErrorCode::None;
};
