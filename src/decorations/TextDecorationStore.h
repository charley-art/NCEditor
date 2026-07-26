#pragma once

#include "decorations/TextDecoration.h"

#include <QHash>
#include <QVector>

class TextDecorationStore {
public:
    void replace(DecorationSource source,
                 int revision,
                 const QVector<TextDecoration>& decorations);
    void clear(DecorationSource source);
    void clearAll();

    QVector<TextDecoration> decorationsInRange(
        DecorationSource source,
        int startOffset,
        int endOffset,
        int revision) const;

    int decorationCount(DecorationSource source) const;
    int revision(DecorationSource source) const;

private:
    struct SourceData {
        QVector<TextDecoration> decorations;
        int revision = -1;
    };

    QHash<int, SourceData> m_sources;
};
