#include "search/SearchState.h"

#include <algorithm>

void SearchState::begin(const QString& query, int requestId, int revision)
{
    m_query = query;
    m_requestId = requestId;
    m_revision = revision;
    m_searching = !query.isEmpty() && !m_queryTooLong;
    clearResults();
}

void SearchState::clearSearch()
{
    clearResults();
    m_query.clear();
    m_revision = -1;
    m_searching = false;
    m_queryTooLong = false;
}

void SearchState::invalidateResults(int revision)
{
    clearResults();
    m_revision = revision;
    m_searching = false;
}

bool SearchState::applyResult(const SearchResult& result)
{
    if (result.canceled || result.requestId != m_requestId
        || result.revision != m_revision || result.query != m_query) {
        return false;
    }
    setMatches(result.matches,
               result.totalCount,
               result.limited,
               result.previousPageAvailable,
               result.nextPageAvailable,
               result.initialIndex);
    m_searching = false;
    return true;
}

QString SearchState::query() const { return m_query; }
int SearchState::requestId() const { return m_requestId; }
int SearchState::revision() const { return m_revision; }
bool SearchState::isSearching() const { return m_searching; }
bool SearchState::queryTooLong() const { return m_queryTooLong; }
void SearchState::setQueryTooLong(bool tooLong) { m_queryTooLong = tooLong; }

void SearchState::clearResults()
{
    m_matches.clear();
    m_totalCount = 0;
    m_limited = false;
    m_previousPageAvailable = false;
    m_nextPageAvailable = false;
    m_currentIndex = -1;
}

const QVector<SearchMatch>& SearchState::matches() const { return m_matches; }
int SearchState::count() const { return m_totalCount; }
int SearchState::storedCount() const { return m_matches.size(); }
bool SearchState::isLimited() const { return m_limited; }
bool SearchState::previousPageAvailable() const { return m_previousPageAvailable; }
bool SearchState::nextPageAvailable() const { return m_nextPageAvailable; }
int SearchState::currentIndex() const { return m_currentIndex; }

SearchMatch SearchState::currentMatch() const
{
    return hasCurrentMatch() ? m_matches.at(m_currentIndex) : SearchMatch();
}

bool SearchState::hasCurrentMatch() const
{
    return m_currentIndex >= 0 && m_currentIndex < m_matches.size();
}

void SearchState::setCurrentIndex(int index)
{
    m_currentIndex = m_matches.isEmpty()
        ? -1
        : std::max(0, std::min(index, m_matches.size() - 1));
}

bool SearchState::next()
{
    if (m_matches.isEmpty()) {
        m_currentIndex = -1;
        return false;
    }
    m_currentIndex = (m_currentIndex + 1) % m_matches.size();
    return true;
}

bool SearchState::previous()
{
    if (m_matches.isEmpty()) {
        m_currentIndex = -1;
        return false;
    }
    m_currentIndex = m_currentIndex <= 0
        ? m_matches.size() - 1
        : m_currentIndex - 1;
    return true;
}

void SearchState::setMatches(const QVector<SearchMatch>& matches,
                             int totalCount,
                             bool limited,
                             bool previousPageAvailable,
                             bool nextPageAvailable,
                             int initialIndex)
{
    m_matches = matches;
    m_totalCount = totalCount;
    m_limited = limited;
    m_previousPageAvailable = previousPageAvailable;
    m_nextPageAvailable = nextPageAvailable;
    setCurrentIndex(initialIndex);
}
