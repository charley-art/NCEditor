#pragma once

#include <QString>
#include <QVector>

struct TextChunk {
    int offset = 0;
    QString text;
};

struct LoadedDocument {
    QString filePath;
    QString displayName;
    QString text;
    QVector<TextChunk> chunks;
    QString encoding = QStringLiteral("UTF-8");
    QString lineEnding = QStringLiteral("\n");
};
