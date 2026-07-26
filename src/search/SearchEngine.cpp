#include "search/SearchEngine.h"

#include <algorithm>
#include <deque>

namespace {

bool isCanceled(const std::shared_ptr<std::atomic_bool>& flag)
{
    return flag && flag->load(std::memory_order_relaxed);
}

QString foldedText(const QString& text)
{
    QString folded;
    folded.resize(text.length());
    for (int index = 0; index < text.length(); ++index) {
        folded[index] = text.at(index).toCaseFolded();
    }
    return folded;
}

QVector<int> prefixTable(const QString& pattern)
{
    QVector<int> prefix(pattern.length(), 0);
    for (int index = 1, matched = 0; index < pattern.length(); ++index) {
        while (matched > 0 && pattern.at(index) != pattern.at(matched)) {
            matched = prefix.at(matched - 1);
        }
        if (pattern.at(index) == pattern.at(matched)) {
            ++matched;
        }
        prefix[index] = matched;
    }
    return prefix;
}

SearchResult initialResult(const SearchRequest& request)
{
    SearchResult result;
    result.query = request.query;
    result.revision = request.snapshot.revision;
    result.requestId = request.requestId;
    return result;
}

SearchRequest rangedRequest(const SearchRequest& request,
                            int startOffset,
                            int endOffset)
{
    SearchRequest ranged = request;
    ranged.startOffset = startOffset;
    ranged.endOffset = endOffset;
    return ranged;
}

template <typename Visitor>
void scanMatches(
    const SearchRequest& request,
    const std::shared_ptr<std::atomic_bool>& cancelFlag,
    Visitor visitor,
    bool* canceled)
{
    if (canceled) {
        *canceled = false;
    }
    if (request.query.isEmpty()) {
        return;
    }
    if (isCanceled(cancelFlag)) {
        if (canceled) {
            *canceled = true;
        }
        return;
    }

    const QString foldedQuery = foldedText(request.query);
    const QVector<int> prefix = prefixTable(foldedQuery);
    const int documentLength = request.snapshot.content.length();
    const int rangeStart =
        std::max(0, std::min(request.startOffset, documentLength));
    const int rangeEnd = request.endOffset < 0
        ? documentLength
        : std::max(
              rangeStart,
              std::min(request.endOffset, documentLength));

    int matched = 0;
    int expectedOffset = rangeStart;
    bool stopped = false;
    request.snapshot.content.forEachChunk(
        [&](int chunkOffset, const QString& text) {
            if (stopped
                || chunkOffset + text.length() <= rangeStart
                || chunkOffset >= rangeEnd) {
                return;
            }

            const int localStart =
                std::max(0, rangeStart - chunkOffset);
            const int localEnd =
                std::min(text.length(), rangeEnd - chunkOffset);
            if (chunkOffset + localStart != expectedOffset) {
                matched = 0;
            }

            for (int index = localStart;
                 index < localEnd && !stopped;
                 ++index) {
                const int globalOffset = chunkOffset + index;
                if (((globalOffset - rangeStart) & 16383) == 0
                    && isCanceled(cancelFlag)) {
                    if (canceled) {
                        *canceled = true;
                    }
                    stopped = true;
                    break;
                }

                const QChar character =
                    text.at(index).toCaseFolded();
                while (matched > 0
                       && character != foldedQuery.at(matched)) {
                    matched = prefix.at(matched - 1);
                }
                if (character == foldedQuery.at(matched)) {
                    ++matched;
                }
                if (matched != foldedQuery.length()) {
                    continue;
                }

                SearchMatch match;
                match.offset =
                    globalOffset - foldedQuery.length() + 1;
                match.length = request.query.length();
                matched = 0;
                if (match.offset < rangeStart
                    || match.offset + match.length > rangeEnd) {
                    continue;
                }
                if (!visitor(match)) {
                    stopped = true;
                }
            }
            expectedOffset = chunkOffset + localEnd;
        });

    if (isCanceled(cancelFlag) && canceled) {
        *canceled = true;
    }
}

QVector<SearchMatch> vectorFromDeque(
    const std::deque<SearchMatch>& matches)
{
    QVector<SearchMatch> result;
    result.reserve(static_cast<int>(matches.size()));
    for (const SearchMatch& match : matches) {
        result.append(match);
    }
    return result;
}

}

SearchResult SearchEngine::findAll(
    const SearchRequest& request,
    const std::shared_ptr<std::atomic_bool>& cancelFlag)
{
    SearchResult result = initialResult(request);
    if (request.query.isEmpty()) {
        result.totalMatchCount = 0;
        return result;
    }

    const int maximum = request.maximumStoredMatches;
    const int beforeLimit = maximum < 0
        ? -1
        : maximum / 2;
    const int preferredOffset = std::max(
        0,
        std::min(
            request.preferredOffset,
            request.snapshot.content.length()));
    QVector<SearchMatch> firstMatches;
    QVector<SearchMatch> centeredMatches;
    std::deque<SearchMatch> beforePreferred;
    if (maximum > 0) {
        firstMatches.reserve(maximum);
        centeredMatches.reserve(maximum);
    }

    bool selected = false;
    bool hasFirstMatch = false;
    SearchMatch firstMatch;
    int selectedBeforeCount = 0;
    int totalCount = 0;
    bool canceled = false;
    scanMatches(
        request,
        cancelFlag,
        [&](const SearchMatch& match) {
            const int ordinal = totalCount++;
            if (!hasFirstMatch) {
                firstMatch = match;
                hasFirstMatch = true;
            }
            if (maximum < 0
                || firstMatches.size() < maximum) {
                firstMatches.append(match);
            }

            if (!selected && match.offset >= preferredOffset) {
                selected = true;
                result.selectedMatch = match;
                result.selectedOrdinal = ordinal;
                selectedBeforeCount =
                    static_cast<int>(beforePreferred.size());
                centeredMatches =
                    vectorFromDeque(beforePreferred);
                if (maximum < 0
                    || centeredMatches.size() < maximum) {
                    centeredMatches.append(match);
                }
                return true;
            }

            if (!selected) {
                if (beforeLimit < 0) {
                    beforePreferred.push_back(match);
                } else if (beforeLimit > 0) {
                    if (static_cast<int>(
                            beforePreferred.size())
                        == beforeLimit) {
                        beforePreferred.pop_front();
                    }
                    beforePreferred.push_back(match);
                }
                return true;
            }

            if (maximum < 0
                || centeredMatches.size() < maximum) {
                centeredMatches.append(match);
            }
            return true;
        },
        &canceled);

    if (canceled) {
        result.canceled = true;
        result.matches.clear();
        result.totalMatchCount = -1;
        result.selectedOrdinal = -1;
        result.selectedMatch = SearchMatch();
        return result;
    }

    result.totalMatchCount = totalCount;
    if (totalCount <= 0) {
        return result;
    }

    if (!selected) {
        result.selectedMatch = firstMatch;
        result.selectedOrdinal = 0;
        result.matches = firstMatches;
        result.cacheFirstOrdinal = 0;
    } else if (maximum < 0 || totalCount <= maximum) {
        result.matches = firstMatches;
        result.cacheFirstOrdinal = 0;
    } else {
        result.matches = centeredMatches;
        result.cacheFirstOrdinal =
            result.selectedOrdinal - selectedBeforeCount;
    }
    return result;
}

SearchResult SearchEngine::findWindow(
    const SearchRequest& request,
    SearchDirection direction,
    int anchorOffset,
    bool wrap,
    const std::shared_ptr<std::atomic_bool>& cancelFlag)
{
    SearchResult result = initialResult(request);
    const int documentLength =
        request.snapshot.content.length();
    anchorOffset = std::max(
        0, std::min(anchorOffset, documentLength));
    const int maximum =
        std::max(0, request.maximumStoredMatches);
    if (request.query.isEmpty() || maximum == 0) {
        return result;
    }

    bool canceled = false;
    const auto collectForward =
        [&](int startOffset, int endOffset) {
            scanMatches(
                rangedRequest(
                    request, startOffset, endOffset),
                cancelFlag,
                [&](const SearchMatch& match) {
                    result.matches.append(match);
                    return result.matches.size() < maximum;
                },
                &canceled);
        };
    const auto collectBackward =
        [&](int startOffset, int endOffset) {
            std::deque<SearchMatch> retained;
            scanMatches(
                rangedRequest(
                    request, startOffset, endOffset),
                cancelFlag,
                [&](const SearchMatch& match) {
                    if (static_cast<int>(retained.size())
                        == maximum) {
                        retained.pop_front();
                    }
                    retained.push_back(match);
                    return true;
                },
                &canceled);
            result.matches = vectorFromDeque(retained);
        };

    if (direction == SearchDirection::Forward) {
        collectForward(anchorOffset, documentLength);
        if (result.matches.isEmpty()
            && !canceled && wrap && anchorOffset > 0) {
            result.wrapped = true;
            collectForward(0, anchorOffset);
        }
    } else {
        collectBackward(0, anchorOffset);
        if (result.matches.isEmpty()
            && !canceled && wrap
            && anchorOffset < documentLength) {
            result.wrapped = true;
            collectBackward(anchorOffset, documentLength);
        }
    }

    if (canceled) {
        result.canceled = true;
        result.matches.clear();
        return result;
    }
    if (!result.matches.isEmpty()) {
        if (direction == SearchDirection::Forward) {
            result.selectedMatch = result.matches.first();
        } else {
            result.selectedMatch = result.matches.last();
        }
    }
    return result;
}

SearchResult SearchEngine::findOne(
    const SearchRequest& request,
    SearchDirection direction,
    int anchorOffset,
    bool wrap,
    const std::shared_ptr<std::atomic_bool>& cancelFlag)
{
    SearchRequest single = request;
    single.maximumStoredMatches = 1;
    return findWindow(
        single,
        direction,
        anchorOffset,
        wrap,
        cancelFlag);
}

QVector<SearchMatch> SearchEngine::findInRange(
    const TextSnapshot& snapshot,
    const QString& query,
    int startOffset,
    int endOffset,
    int maximumMatches)
{
    SearchRequest request;
    request.snapshot = snapshot;
    request.query = query;
    request.preferredOffset = startOffset;
    request.startOffset = startOffset;
    request.endOffset = endOffset;
    request.maximumStoredMatches = maximumMatches;
    return findAll(request).matches;
}

bool SearchEngine::matchesAt(
    const TextSnapshot& snapshot,
    const QString& query,
    int offset)
{
    if (query.isEmpty() || offset < 0
        || offset + query.length()
            > snapshot.content.length()) {
        return false;
    }
    return QString::compare(
        snapshot.content.text(offset, query.length()),
        query,
        Qt::CaseInsensitive) == 0;
}
