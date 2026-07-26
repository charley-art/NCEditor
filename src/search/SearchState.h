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
    int count() const;
    bool isTruncated() const;
    int currentIndex() const;
    SearchMatch currentMatch() const;
    bool hasCurrentMatch() const;
    void setCurrentIndex(int index);
    void setCurrentMatch(const SearchMatch& match);
    bool selectFirstAtOrAfter(int offset);
    bool nextCached(bool wrap);
    bool previousCached(bool wrap);

private:
    int indexOfMatch(const SearchMatch& match) const;

    QString m_query;
    QVector<SearchMatch> m_matches;
    SearchMatch m_currentMatch;
    int m_requestId = 0;
    int m_revision = -1;
    int m_currentIndex = -1;
    bool m_hasCurrentMatch = false;
    bool m_searching = false;
    bool m_queryTooLong = false;
    bool m_truncated = false;
};
