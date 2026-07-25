#include "search/SearchEngine.h"

#include <algorithm>

namespace {

bool isCanceled(const std::shared_ptr<std::atomic_bool>& flag)
{
    return flag && flag->load(std::memory_order_relaxed);
}

}

SearchResult SearchEngine::search(const SearchRequest& request,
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

    QString foldedQuery;
    foldedQuery.resize(request.query.length());
    for (int i = 0; i < request.query.length(); ++i) {
        if ((i & 4095) == 0 && isCanceled(cancelFlag)) {
            result.canceled = true;
            return result;
        }
        foldedQuery[i] = request.query.at(i).toCaseFolded();
    }

    QVector<int> prefix(foldedQuery.length(), 0);
    for (int i = 1, matched = 0; i < foldedQuery.length(); ++i) {
        while (matched > 0 && foldedQuery.at(i) != foldedQuery.at(matched)) {
            matched = prefix.at(matched - 1);
        }
        if (foldedQuery.at(i) == foldedQuery.at(matched)) {
            ++matched;
        }
        prefix[i] = matched;
    }

    const int documentLength = !request.snapshot.spans.isEmpty()
        ? request.snapshot.spans.last().offset + request.snapshot.spans.last().length
        : (!request.snapshot.chunks.isEmpty()
               ? request.snapshot.chunks.last().offset + request.snapshot.chunks.last().text.length()
               : request.snapshot.text.length());
    const int startOffset = std::max(0, std::min(request.startOffset, documentLength));
    const int endOffset = request.endOffset < 0
        ? -1
        : std::max(0, std::min(request.endOffset, documentLength));
    const int maxStored = request.maximumStoredMatches;
    int eligibleCount = 0;
    bool stopped = false;

    auto recordMatch = [&](int offset) {
        if (offset < startOffset) {
            return true;
        }
        if (endOffset >= 0 && offset >= endOffset) {
            stopped = true;
            return false;
        }

        ++eligibleCount;
        SearchMatch match;
        match.offset = offset;
        match.length = request.query.length();
        if (request.keepLastMatches) {
            if (maxStored < 0 || result.matches.size() < maxStored) {
                result.matches.append(match);
            } else if (maxStored > 0) {
                result.matches[(eligibleCount - 1) % maxStored] = match;
                result.limited = true;
            }
            return true;
        }

        if (maxStored < 0 || result.matches.size() < maxStored) {
            result.matches.append(match);
            return true;
        }
        result.limited = true;
        stopped = true;
        return false;
    };

    int matched = 0;
    int expectedOffset = startOffset;
    auto scanSegment = [&](const QString& text, int textStart, int length, int baseOffset) {
        if (stopped || length <= 0 || baseOffset + length <= startOffset) {
            return;
        }
        int localStart = std::max(0, startOffset - baseOffset);
        if (baseOffset + localStart != expectedOffset) {
            matched = 0;
        }
        for (int i = localStart; i < length && !stopped; ++i) {
            const int globalOffset = baseOffset + i;
            if (((globalOffset - startOffset) & 16383) == 0 && isCanceled(cancelFlag)) {
                result.canceled = true;
                stopped = true;
                return;
            }
            if (endOffset >= 0 && globalOffset >= endOffset + foldedQuery.length()) {
                stopped = true;
                return;
            }
            const QChar ch = text.at(textStart + i).toCaseFolded();
            while (matched > 0 && ch != foldedQuery.at(matched)) {
                matched = prefix.at(matched - 1);
            }
            if (ch == foldedQuery.at(matched)) {
                ++matched;
            }
            if (matched == foldedQuery.length()) {
                if (!recordMatch(globalOffset - foldedQuery.length() + 1)) {
                    return;
                }
                // Search results intentionally use non-overlapping matches.
                matched = 0;
            }
        }
        expectedOffset = baseOffset + length;
    };

    if (!request.snapshot.spans.isEmpty()) {
        for (const TextSpan& span : request.snapshot.spans) {
            scanSegment(span.buffer, span.start, span.length, span.offset);
            if (stopped) {
                break;
            }
        }
    } else if (!request.snapshot.chunks.isEmpty()) {
        for (const TextChunk& chunk : request.snapshot.chunks) {
            scanSegment(chunk.text, 0, chunk.text.length(), chunk.offset);
            if (stopped) {
                break;
            }
        }
    } else {
        scanSegment(request.snapshot.text, 0, request.snapshot.text.length(), 0);
    }

    if (result.canceled || isCanceled(cancelFlag)) {
        result.canceled = true;
        result.matches.clear();
        return result;
    }

    if (request.keepLastMatches && maxStored > 0 && eligibleCount > maxStored) {
        QVector<SearchMatch> ordered;
        ordered.reserve(result.matches.size());
        const int oldestIndex = eligibleCount % maxStored;
        for (int i = 0; i < result.matches.size(); ++i) {
            ordered.append(result.matches.at((oldestIndex + i) % result.matches.size()));
        }
        result.matches.swap(ordered);
        result.totalCount = maxStored + 1;
    } else {
        result.totalCount = eligibleCount;
    }
    result.previousPageAvailable = request.keepLastMatches ? result.limited : startOffset > 0;
    result.nextPageAvailable = request.keepLastMatches || (!request.keepLastMatches && result.limited);
    result.initialIndex = request.keepLastMatches && !result.matches.isEmpty()
        ? result.matches.size() - 1
        : 0;
    result.limited = result.previousPageAvailable || result.nextPageAvailable;
    return result;
}
