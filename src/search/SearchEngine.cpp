#include "search/SearchEngine.h"

#include <algorithm>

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

SearchResult scan(const SearchRequest& request,
                  bool keepLastMatch,
                  const std::shared_ptr<std::atomic_bool>& cancelFlag)
{
    SearchResult result;
    result.query = request.query;
    result.revision = request.snapshot.revision;
    result.requestId = request.requestId;

    if (request.query.isEmpty() || isCanceled(cancelFlag)) {
        result.canceled = isCanceled(cancelFlag);
        return result;
    }

    const QString foldedQuery = foldedText(request.query);
    const QVector<int> prefix = prefixTable(foldedQuery);
    const int documentLength = request.snapshot.content.length();
    const int rangeStart =
        std::max(0, std::min(request.startOffset, documentLength));
    const int rangeEnd = request.endOffset < 0
        ? documentLength
        : std::max(rangeStart,
                   std::min(request.endOffset, documentLength));
    const int maximum = request.maximumStoredMatches;
    int matched = 0;
    int expectedOffset = rangeStart;
    bool stopped = false;

    request.snapshot.content.forEachChunk(
        [&](int chunkOffset, const QString& text) {
            if (stopped || chunkOffset + text.length() <= rangeStart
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
                    result.canceled = true;
                    stopped = true;
                    break;
                }

                const QChar character = text.at(index).toCaseFolded();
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

                if (keepLastMatch) {
                    if (result.matches.isEmpty()) {
                        result.matches.append(match);
                    } else {
                        result.matches[0] = match;
                    }
                    continue;
                }

                if (maximum < 0
                    || result.matches.size() < maximum) {
                    result.matches.append(match);
                } else {
                    result.truncated = true;
                    stopped = true;
                }
            }
            expectedOffset = chunkOffset + localEnd;
        });

    if (result.canceled || isCanceled(cancelFlag)) {
        result.canceled = true;
        result.matches.clear();
        result.truncated = false;
    }
    return result;
}

SearchRequest rangedRequest(const SearchRequest& request,
                            int startOffset,
                            int endOffset,
                            int maximum)
{
    SearchRequest ranged = request;
    ranged.startOffset = startOffset;
    ranged.endOffset = endOffset;
    ranged.maximumStoredMatches = maximum;
    return ranged;
}

}

SearchResult SearchEngine::findAll(
    const SearchRequest& request,
    const std::shared_ptr<std::atomic_bool>& cancelFlag)
{
    return scan(request, false, cancelFlag);
}

SearchResult SearchEngine::findOne(
    const SearchRequest& request,
    SearchDirection direction,
    int anchorOffset,
    bool wrap,
    const std::shared_ptr<std::atomic_bool>& cancelFlag)
{
    const int length = request.snapshot.content.length();
    anchorOffset = std::max(0, std::min(anchorOffset, length));
    SearchResult result;
    if (direction == SearchDirection::Forward) {
        result = scan(
            rangedRequest(request, anchorOffset, length, 1),
            false,
            cancelFlag);
        if (result.matches.isEmpty() && !result.canceled && wrap) {
            result = scan(
                rangedRequest(request, 0, anchorOffset, 1),
                false,
                cancelFlag);
        }
        return result;
    }

    result = scan(
        rangedRequest(request, 0, anchorOffset, 1),
        true,
        cancelFlag);
    if (result.matches.isEmpty() && !result.canceled && wrap) {
        result = scan(
            rangedRequest(request, anchorOffset, length, 1),
            true,
            cancelFlag);
    }
    return result;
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
        || offset + query.length() > snapshot.content.length()) {
        return false;
    }
    return QString::compare(
        snapshot.content.text(offset, query.length()),
        query,
        Qt::CaseInsensitive) == 0;
}
