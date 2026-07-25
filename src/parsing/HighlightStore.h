#pragma once

#include "parsing/Token.h"

#include <QHash>
#include <QString>
#include <QVector>

struct ChangeSet;

class HighlightStore {
public:
    void clear();
    void invalidateFromLine(int firstLine);
    void invalidateLine(int line);
    void applyChange(const ChangeSet& changes);
    void retainLineRange(int firstLine, int lastLine);
    void updateVisibleText(int line, int firstColumn, const QString& text);
    const QVector<Token>& tokensForVisibleText(int line, int firstColumn, const QString& text) const;
    int cachedLineCount() const;
    bool isLineCached(int line) const;

private:
    struct CachedLine {
        int firstColumn = 0;
        QString text;
        QVector<Token> tokens;
    };

    static QVector<Token> tokenizeVisibleText(int line, int firstColumn, const QString& text);

private:
    QHash<int, CachedLine> m_lineCache;
};
