#pragma once

#include <QString>
#include <QVector>

struct TextChunk {
    int offset = 0;
    QString text;
};

struct TextSpan {
    int offset = 0;
    QString buffer;
    int start = 0;
    int length = 0;
};

struct TextSnapshot {
    QString filePath;
    QString text;
    QVector<TextChunk> chunks;
    QVector<TextSpan> spans;
    QString encoding = QStringLiteral("UTF-8");
    QString lineEnding = QStringLiteral("\n");
    int revision = 0;
    int contentStateId = 0;
};
