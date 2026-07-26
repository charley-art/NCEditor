#include "search/SearchState.h"

#include <algorithm>

void SearchState::begin(
    const QString& query,
    int requestId,
    int revision)
{
    m_query = query;
    m_requestId = requestId;
    m_revision = revision;
    m_searching = !query.isEmpty() && !m_queryTooLong;
    clearResults();
}

void SearchState::beginNavigation(int requestId)
{
    m_requestId = requestId;
    m_searching = !m_query.isEmpty() && !m_queryTooLong;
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

bool SearchState::accepts(const SearchResult& result) const
{
    return !result.canceled
        && result.requestId == m_requestId
        && result.revision == m_revision
        && result.query == m_query;
}

bool SearchState::applyResult(const SearchResult& result)
{
    if (!accepts(result)
        || result.totalMatchCount < 0) {
        return false;
    }
    m_matches = result.matches;
    m_totalMatchCount = result.totalMatchCount;
    m_cacheFirstOrdinal = std::max(
        0, result.cacheFirstOrdinal);
    m_searching = false;
    if (result.selectedOrdinal >= 0
        && result.selectedOrdinal < m_totalMatchCount
        && result.selectedMatch.length > 0) {
        setCurrentMatch(
            result.selectedMatch,
            result.selectedOrdinal);
    } else {
        m_currentMatch = SearchMatch();
        m_currentOrdinal = -1;
        m_hasCurrentMatch = false;
    }
    return true;
}

QString SearchState::query() const { return m_query; }
int SearchState::requestId() const { return m_requestId; }
int SearchState::revision() const { return m_revision; }
bool SearchState::isSearching() const { return m_searching; }
bool SearchState::queryTooLong() const { return m_queryTooLong; }
void SearchState::setQueryTooLong(bool tooLong)
{
    m_queryTooLong = tooLong;
}

void SearchState::clearResults()
{
    m_matches.clear();
    m_currentMatch = SearchMatch();
    m_totalMatchCount = 0;
    m_cacheFirstOrdinal = 0;
    m_currentOrdinal = -1;
    m_hasCurrentMatch = false;
}

const QVector<SearchMatch>& SearchState::matches() const
{
    return m_matches;
}

int SearchState::cachedMatchCount() const
{
    return m_matches.size();
}

int SearchState::totalMatchCount() const
{
    return m_totalMatchCount;
}

int SearchState::cacheFirstOrdinal() const
{
    return m_cacheFirstOrdinal;
}

int SearchState::currentOrdinal() const
{
    return m_currentOrdinal;
}

int SearchState::cachedIndex() const
{
    if (!m_hasCurrentMatch) {
        return -1;
    }
    const int index =
        m_currentOrdinal - m_cacheFirstOrdinal;
    if (index < 0 || index >= m_matches.size()) {
        return -1;
    }
    const SearchMatch& cached = m_matches.at(index);
    return cached.offset == m_currentMatch.offset
            && cached.length == m_currentMatch.length
        ? index
        : -1;
}

bool SearchState::hasCompleteMatchSet() const
{
    return m_cacheFirstOrdinal == 0
        && m_totalMatchCount == m_matches.size();
}

SearchMatch SearchState::currentMatch() const
{
    return m_hasCurrentMatch
        ? m_currentMatch
        : SearchMatch();
}

bool SearchState::hasCurrentMatch() const
{
    return m_hasCurrentMatch;
}

void SearchState::replaceWindow(
    const QVector<SearchMatch>& matches,
    int firstOrdinal)
{
    m_searching = false;
    m_matches = matches;
    m_cacheFirstOrdinal = std::max(0, firstOrdinal);
}

void SearchState::setCurrentCachedIndex(int index)
{
    if (index < 0 || index >= m_matches.size()) {
        m_currentMatch = SearchMatch();
        m_currentOrdinal = -1;
        m_hasCurrentMatch = false;
        return;
    }
    m_currentMatch = m_matches.at(index);
    m_currentOrdinal = m_cacheFirstOrdinal + index;
    m_hasCurrentMatch = true;
}

void SearchState::setCurrentMatch(
    const SearchMatch& match,
    int ordinal)
{
    m_searching = false;
    if (match.length <= 0
        || ordinal < 0
        || ordinal >= m_totalMatchCount) {
        m_currentMatch = SearchMatch();
        m_currentOrdinal = -1;
        m_hasCurrentMatch = false;
        return;
    }
    m_currentMatch = match;
    m_currentOrdinal = ordinal;
    m_hasCurrentMatch = true;
}

bool SearchState::nextInWindow(bool wrap)
{
    if (m_matches.isEmpty()) {
        return false;
    }
    const int index = cachedIndex();
    if (index >= 0 && index + 1 < m_matches.size()) {
        setCurrentCachedIndex(index + 1);
        return true;
    }
    if (wrap && hasCompleteMatchSet()) {
        setCurrentCachedIndex(0);
        return true;
    }
    return false;
}

bool SearchState::previousInWindow(bool wrap)
{
    if (m_matches.isEmpty()) {
        return false;
    }
    const int index = cachedIndex();
    if (index > 0) {
        setCurrentCachedIndex(index - 1);
        return true;
    }
    if (wrap && hasCompleteMatchSet()) {
        setCurrentCachedIndex(m_matches.size() - 1);
        return true;
    }
    return false;
}
