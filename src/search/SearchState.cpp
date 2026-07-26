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
    if (!accepts(result)) {
        return false;
    }
    m_matches = result.matches;
    m_truncated = result.truncated;
    m_searching = false;
    m_currentIndex = -1;
    m_hasCurrentMatch = false;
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
    m_currentMatch = SearchMatch();
    m_currentIndex = -1;
    m_hasCurrentMatch = false;
    m_truncated = false;
}

const QVector<SearchMatch>& SearchState::matches() const
{
    return m_matches;
}

int SearchState::count() const { return m_matches.size(); }
bool SearchState::isTruncated() const { return m_truncated; }
int SearchState::currentIndex() const { return m_currentIndex; }

SearchMatch SearchState::currentMatch() const
{
    return m_hasCurrentMatch ? m_currentMatch : SearchMatch();
}

bool SearchState::hasCurrentMatch() const
{
    return m_hasCurrentMatch;
}

void SearchState::setCurrentIndex(int index)
{
    if (index < 0 || index >= m_matches.size()) {
        m_currentIndex = -1;
        m_currentMatch = SearchMatch();
        m_hasCurrentMatch = false;
        return;
    }
    m_currentIndex = index;
    m_currentMatch = m_matches.at(index);
    m_hasCurrentMatch = true;
}

void SearchState::setCurrentMatch(const SearchMatch& match)
{
    m_currentMatch = match;
    m_hasCurrentMatch = match.length > 0;
    m_currentIndex = m_hasCurrentMatch ? indexOfMatch(match) : -1;
    m_searching = false;
}

bool SearchState::selectFirstAtOrAfter(int offset)
{
    if (m_matches.isEmpty()) {
        setCurrentIndex(-1);
        return false;
    }
    const auto match = std::lower_bound(
        m_matches.cbegin(), m_matches.cend(), offset,
        [](const SearchMatch& candidate, int position) {
            return candidate.offset < position;
        });
    if (match == m_matches.cend()) {
        setCurrentIndex(-1);
        return false;
    }
    setCurrentIndex(static_cast<int>(
        std::distance(m_matches.cbegin(), match)));
    return true;
}

bool SearchState::nextCached(bool wrap)
{
    if (m_matches.isEmpty()) {
        return false;
    }
    if (m_currentIndex < 0) {
        if (m_hasCurrentMatch && !wrap) {
            return false;
        }
        return selectFirstAtOrAfter(0);
    }
    if (m_currentIndex + 1 < m_matches.size()) {
        setCurrentIndex(m_currentIndex + 1);
        return true;
    }
    if (wrap) {
        setCurrentIndex(0);
        return true;
    }
    return false;
}

bool SearchState::previousCached(bool wrap)
{
    if (m_matches.isEmpty()) {
        return false;
    }
    if (m_currentIndex > 0) {
        setCurrentIndex(m_currentIndex - 1);
        return true;
    }
    if (m_currentIndex < 0 && m_hasCurrentMatch && !wrap) {
        return false;
    }
    if (m_currentIndex < 0 && m_hasCurrentMatch) {
        const auto match = std::lower_bound(
            m_matches.cbegin(), m_matches.cend(), m_currentMatch.offset,
            [](const SearchMatch& candidate, int position) {
                return candidate.offset < position;
            });
        if (match != m_matches.cbegin()) {
            setCurrentIndex(static_cast<int>(
                std::distance(m_matches.cbegin(), match - 1)));
            return true;
        }
    }
    if (wrap) {
        setCurrentIndex(m_matches.size() - 1);
        return true;
    }
    return false;
}

int SearchState::indexOfMatch(const SearchMatch& match) const
{
    const auto candidate = std::lower_bound(
        m_matches.cbegin(), m_matches.cend(), match.offset,
        [](const SearchMatch& stored, int offset) {
            return stored.offset < offset;
        });
    if (candidate == m_matches.cend()
        || candidate->offset != match.offset
        || candidate->length != match.length) {
        return -1;
    }
    return static_cast<int>(
        std::distance(m_matches.cbegin(), candidate));
}
