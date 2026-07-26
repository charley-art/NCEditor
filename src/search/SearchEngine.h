#pragma once

#include "io/DocumentTransfer.h"

#include <QString>
#include <QVector>

#include <atomic>
#include <memory>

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
        const std::shared_ptr<std::atomic_bool>& cancelFlag = {});
    static SearchResult findOne(
        const SearchRequest& request,
        SearchDirection direction,
        int anchorOffset,
        bool wrap,
        const std::shared_ptr<std::atomic_bool>& cancelFlag = {});
    static SearchResult findWindow(
        const SearchRequest& request,
        SearchDirection direction,
        int anchorOffset,
        bool wrap,
        const std::shared_ptr<std::atomic_bool>& cancelFlag = {});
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
