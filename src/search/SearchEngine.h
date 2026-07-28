#pragma once

#include "io/DocumentTransfer.h"

#include <QString>
#include <QVector>

class TaskContext;

enum class SearchDirection {
    Forward,
    Backward
};

struct SearchMatch {
    int offset = 0;
    int length = 0;
};

struct SearchRequest {
    TextSnapshot snapshot;
    QString query;
    int requestId = 0;
    int maximumStoredMatches = 1000;
    int preferredOffset = 0;
    int startOffset = 0;
    int endOffset = -1;
};

struct SearchResult {
    QString query;
    QVector<SearchMatch> matches;
    int revision = -1;
    int requestId = 0;
    int totalMatchCount = -1;
    int cacheFirstOrdinal = 0;
    int selectedOrdinal = -1;
    SearchMatch selectedMatch;
    bool wrapped = false;
    bool canceled = false;
};

class SearchEngine {
public:
    static SearchResult findAll(
        const SearchRequest& request,
        TaskContext* context = nullptr);
    static SearchResult findOne(
        const SearchRequest& request,
        SearchDirection direction,
        int anchorOffset,
        bool wrap,
        TaskContext* context = nullptr);
    static SearchResult findWindow(
        const SearchRequest& request,
        SearchDirection direction,
        int anchorOffset,
        bool wrap,
        TaskContext* context = nullptr);
    static QVector<SearchMatch> findInRange(
        const TextSnapshot& snapshot,
        const QString& query,
        int startOffset,
        int endOffset,
        int maximumMatches);
    static bool matchesAt(
        const TextSnapshot& snapshot,
        const QString& query,
        int offset);
};
