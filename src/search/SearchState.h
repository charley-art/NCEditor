#pragma once

#include "search/SearchEngine.h"

class SearchState {
public:
    void begin(const QString& query, int requestId, int revision);
    void beginNavigation(int requestId);
    void clearSearch();
    void invalidateResults(int revision);
    bool accepts(const SearchResult& result) const;
    bool applyResult(const SearchResult& result);

    QString query() const;
    int requestId() const;
    int revision() const;
    bool isSearching() const;
    bool queryTooLong() const;
    void setQueryTooLong(bool tooLong);

    void clearResults();
    const QVector<SearchMatch>& matches() const;
    int cachedMatchCount() const;
    int totalMatchCount() const;
    int cacheFirstOrdinal() const;
    int currentOrdinal() const;
    int cachedIndex() const;
    bool hasCompleteMatchSet() const;
    SearchMatch currentMatch() const;
    bool hasCurrentMatch() const;
    void replaceWindow(
        const QVector<SearchMatch>& matches,
        int firstOrdinal);
    void setCurrentCachedIndex(int index);
    void setCurrentMatch(
        const SearchMatch& match,
        int ordinal);
    bool nextInWindow(bool wrap);
    bool previousInWindow(bool wrap);

private:
    QString m_query;
    QVector<SearchMatch> m_matches;
    SearchMatch m_currentMatch;
    int m_requestId = 0;
    int m_revision = -1;
    int m_totalMatchCount = 0;
    int m_cacheFirstOrdinal = 0;
    int m_currentOrdinal = -1;
    bool m_hasCurrentMatch = false;
    bool m_searching = false;
    bool m_queryTooLong = false;
};
