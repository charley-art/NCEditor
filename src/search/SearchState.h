#pragma once

#include "search/SearchTypes.h"

class SearchState {
public:
    void begin(const QString& query, int requestId, int revision);
    void clearSearch();
    void invalidateResults(int revision);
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
    int storedCount() const;
    bool isLimited() const;
    bool previousPageAvailable() const;
    bool nextPageAvailable() const;
    int currentIndex() const;
    SearchMatch currentMatch() const;
    bool hasCurrentMatch() const;
    void setCurrentIndex(int index);
    bool next();
    bool previous();

private:
    void setMatches(const QVector<SearchMatch>& matches,
                    int totalCount,
                    bool limited,
                    bool previousPageAvailable,
                    bool nextPageAvailable,
                    int initialIndex);

    QString m_query;
    QVector<SearchMatch> m_matches;
    int m_requestId = 0;
    int m_revision = -1;
    int m_totalCount = 0;
    int m_currentIndex = -1;
    bool m_searching = false;
    bool m_queryTooLong = false;
    bool m_limited = false;
    bool m_previousPageAvailable = false;
    bool m_nextPageAvailable = false;
};
