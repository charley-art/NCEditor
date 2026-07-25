#include "parsing/HighlightStore.h"

#include "document/ChangeSet.h"

#include <QColor>

#include <algorithm>
#include <utility>

namespace {

bool isNcLetter(QChar ch)
{
    return ch.isLetter();
}

bool isNumberStart(const QString& text, int index)
{
    if (index < 0 || index >= text.length()) {
        return false;
    }
    const QChar ch = text.at(index);
    if (ch.isDigit()) {
        return true;
    }
    if ((ch == QLatin1Char('+') || ch == QLatin1Char('-') || ch == QLatin1Char('.')) && index + 1 < text.length()) {
        return text.at(index + 1).isDigit();
    }
    return false;
}

int consumeNumber(const QString& text, int index)
{
    int i = index;
    if (i < text.length() && (text.at(i) == QLatin1Char('+') || text.at(i) == QLatin1Char('-'))) {
        ++i;
    }
    bool consumedDot = false;
    while (i < text.length()) {
        const QChar ch = text.at(i);
        if (ch.isDigit()) {
            ++i;
            continue;
        }
        if (ch == QLatin1Char('.') && !consumedDot) {
            consumedDot = true;
            ++i;
            continue;
        }
        break;
    }
    return std::max(index + 1, i);
}

QColor colorForWord(QChar letter)
{
    const QChar upper = letter.toUpper();
    if (upper == QLatin1Char('G') || upper == QLatin1Char('M')) {
        return QColor(100, 217, 255);
    }
    if (upper == QLatin1Char('X') || upper == QLatin1Char('Y') || upper == QLatin1Char('Z')
        || upper == QLatin1Char('A') || upper == QLatin1Char('B') || upper == QLatin1Char('C')
        || upper == QLatin1Char('I') || upper == QLatin1Char('J') || upper == QLatin1Char('K')
        || upper == QLatin1Char('R') || upper == QLatin1Char('F') || upper == QLatin1Char('S')
        || upper == QLatin1Char('T') || upper == QLatin1Char('N')) {
        return QColor(145, 199, 255);
    }
    return QColor(235, 240, 247);
}

}

void HighlightStore::clear()
{
    m_lineCache.clear();
}

void HighlightStore::invalidateFromLine(int firstLine)
{
    firstLine = std::max(0, firstLine);
    for (auto it = m_lineCache.begin(); it != m_lineCache.end();) {
        if (it.key() >= firstLine) {
            it = m_lineCache.erase(it);
        } else {
            ++it;
        }
    }
}

void HighlightStore::invalidateLine(int line)
{
    m_lineCache.remove(std::max(0, line));
}

void HighlightStore::applyChange(const ChangeSet& changes)
{
    const int firstLine = std::max(0, changes.firstAffectedLine);
    if (!changes.lineStructureChanged) {
        invalidateLine(firstLine);
        return;
    }

    const int lastLine = std::max(firstLine, changes.lastAffectedLine);
    QHash<int, CachedLine> remapped;
    remapped.reserve(m_lineCache.size());
    for (auto it = m_lineCache.begin(); it != m_lineCache.end(); ++it) {
        const int oldLine = it.key();
        if (oldLine >= firstLine && oldLine <= lastLine) {
            continue;
        }

        int newLine = oldLine;
        if (oldLine > lastLine) {
            newLine += changes.lineDelta;
        }
        if (newLine < 0) {
            continue;
        }

        CachedLine cached = std::move(it.value());
        if (newLine != oldLine) {
            for (Token& token : cached.tokens) {
                token.line = newLine;
            }
        }
        remapped.insert(newLine, std::move(cached));
    }
    m_lineCache.swap(remapped);
}

void HighlightStore::retainLineRange(int firstLine, int lastLine)
{
    firstLine = std::max(0, firstLine);
    lastLine = std::max(firstLine, lastLine);
    for (auto it = m_lineCache.begin(); it != m_lineCache.end();) {
        if (it.key() < firstLine || it.key() > lastLine) {
            it = m_lineCache.erase(it);
        } else {
            ++it;
        }
    }
}

void HighlightStore::updateVisibleText(int line, int firstColumn, const QString& text)
{
    auto cached = m_lineCache.find(line);
    if (cached != m_lineCache.end() && cached->firstColumn == firstColumn && cached->text == text) {
        return;
    }

    CachedLine next;
    next.firstColumn = firstColumn;
    next.text = text;
    next.tokens = tokenizeVisibleText(line, firstColumn, text);
    m_lineCache.insert(line, std::move(next));
}

const QVector<Token>& HighlightStore::tokensForVisibleText(int line,
                                                            int firstColumn,
                                                            const QString& text) const
{
    static const QVector<Token> EmptyTokens;
    const auto cached = m_lineCache.constFind(line);
    if (cached == m_lineCache.cend()
        || cached->firstColumn != firstColumn
        || cached->text != text) {
        return EmptyTokens;
    }
    return cached->tokens;
}

int HighlightStore::cachedLineCount() const
{
    return m_lineCache.size();
}

bool HighlightStore::isLineCached(int line) const
{
    return m_lineCache.contains(line);
}

QVector<Token> HighlightStore::tokenizeVisibleText(int line, int firstColumn, const QString& text)
{
    QVector<Token> tokens;
    int i = 0;
    while (i < text.length()) {
        const QChar ch = text.at(i);
        if (ch == QLatin1Char('(')) {
            const int start = i;
            int end = text.indexOf(QLatin1Char(')'), i + 1);
            if (end < 0) {
                end = text.length() - 1;
            }
            Token token;
            token.line = line;
            token.startColumn = firstColumn + start;
            token.length = end - start + 1;
            token.color = QColor(122, 196, 143);
            tokens.append(token);
            i = end + 1;
            continue;
        }

        if (isNcLetter(ch)) {
            const int start = i;
            ++i;
            while (i < text.length() && isNumberStart(text, i)) {
                i = consumeNumber(text, i);
            }
            Token token;
            token.line = line;
            token.startColumn = firstColumn + start;
            token.length = i - start;
            token.color = colorForWord(ch);
            tokens.append(token);
            continue;
        }

        if (isNumberStart(text, i)) {
            const int start = i;
            i = consumeNumber(text, i);
            Token token;
            token.line = line;
            token.startColumn = firstColumn + start;
            token.length = i - start;
            token.color = QColor(202, 255, 166);
            tokens.append(token);
            continue;
        }

        ++i;
    }
    return tokens;
}
