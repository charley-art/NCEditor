#pragma once

#include "io/TextSnapshot.h"

#include <QString>

struct LoadedDocument {
    QString filePath;
    QString displayName;
    QString text;
    QVector<TextChunk> chunks;
    QVector<int> lineStarts;
    QString encoding = QStringLiteral("UTF-8");
    QString lineEnding = QStringLiteral("\n");
};
