#pragma once

#include <QString>
#include <QVector>

#include <cstddef>

struct TextSliceSpan {
    QString buffer;
    int start = 0;
    int length = 0;
};

struct TextSlice {
    QVector<TextSliceSpan> spans;
    QVector<int> relativeLineStarts;
    int totalLength = 0;
    bool lineStartsKnown = false;

    bool isEmpty() const
    {
        return totalLength <= 0;
    }

    int length() const
    {
        return totalLength;
    }

    int lineBreakCount() const
    {
        if (lineStartsKnown) {
            return relativeLineStarts.size();
        }
        int count = 0;
        for (const TextSliceSpan& span : spans) {
            const int end = qMin(span.buffer.length(), span.start + span.length);
            for (int i = qMax(0, span.start); i < end; ++i) {
                if (span.buffer.at(i) == QLatin1Char('\n')) {
                    ++count;
                }
            }
        }
        return count;
    }

    std::size_t estimatedMemoryBytes() const
    {
        const int safeLength = totalLength > 0 ? totalLength : 0;
        return sizeof(TextSlice)
            + static_cast<std::size_t>(spans.capacity()) * sizeof(TextSliceSpan)
            + static_cast<std::size_t>(relativeLineStarts.capacity()) * sizeof(int)
            + static_cast<std::size_t>(safeLength) * sizeof(QChar);
    }

    QString toString() const
    {
        QString result;
        result.reserve(totalLength);
        for (const TextSliceSpan& span : spans) {
            if (span.length > 0) {
                result.append(span.buffer.constData() + span.start, span.length);
            }
        }
        return result;
    }
};
