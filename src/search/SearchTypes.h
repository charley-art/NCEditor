#pragma once

#include "io/TextSnapshot.h"

#include <QString>
#include <QVector>

struct SearchMatch {
    int offset = 0;
    int length = 0;
};

struct SearchRequest {
    TextSnapshot snapshot;
    QString query;
    int requestId = 0;
    int maximumStoredMatches = 1000;
    int startOffset = 0;
    int endOffset = -1;
    bool keepLastMatches = false;
};

struct SearchResult {
    QString query;
    QVector<SearchMatch> matches;
    int totalCount = 0;
    int revision = -1;
    int requestId = 0;
    bool limited = false;
    bool canceled = false;
    bool previousPageAvailable = false;
    bool nextPageAvailable = false;
    int initialIndex = 0;
};
