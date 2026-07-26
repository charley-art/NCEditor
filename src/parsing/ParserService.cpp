#include "parsing/ParserService.h"

#include <algorithm>

namespace {

bool isNumberStart(const QString& text, int index)
{
    if (index < 0 || index >= text.length()) {
        return false;
    }
    const QChar ch = text.at(index);
    if (ch.isDigit()) {
        return true;
    }
    return (ch == QLatin1Char('+')
            || ch == QLatin1Char('-')
            || ch == QLatin1Char('.'))
        && index + 1 < text.length()
        && text.at(index + 1).isDigit();
}

int consumeNumber(const QString& text, int index)
{
    int current = index;
    if (current < text.length()
        && (text.at(current) == QLatin1Char('+')
            || text.at(current) == QLatin1Char('-'))) {
        ++current;
    }
    bool consumedDot = false;
    while (current < text.length()) {
        const QChar ch = text.at(current);
        if (ch.isDigit()) {
            ++current;
        } else if (ch == QLatin1Char('.') && !consumedDot) {
            consumedDot = true;
            ++current;
        } else {
            break;
        }
    }
    return std::max(index + 1, current);
}

DecorationKind kindForAddress(QChar letter)
{
    const QChar upper = letter.toUpper();
    return upper == QLatin1Char('G') || upper == QLatin1Char('M')
        ? DecorationKind::SyntaxCommand
        : DecorationKind::SyntaxAddress;
}

void appendDecoration(QVector<TextDecoration>* decorations,
                      int documentOffset,
                      int start,
                      int length,
                      DecorationKind kind)
{
    TextDecoration decoration;
    decoration.offset = documentOffset + start;
    decoration.length = length;
    decoration.kind = kind;
    decorations->append(decoration);
}

}

QVector<TextDecoration> ParserService::parseVisibleText(
    int documentOffset,
    const QString& text) const
{
    QVector<TextDecoration> decorations;
    int index = 0;
    while (index < text.length()) {
        const QChar character = text.at(index);
        if (character == QLatin1Char('(')) {
            const int start = index;
            int end = text.indexOf(QLatin1Char(')'), index + 1);
            if (end < 0) {
                end = text.length() - 1;
            }
            appendDecoration(&decorations,
                             documentOffset,
                             start,
                             end - start + 1,
                             DecorationKind::SyntaxComment);
            index = end + 1;
            continue;
        }

        if (character.isLetter()) {
            const int start = index;
            ++index;
            while (index < text.length() && isNumberStart(text, index)) {
                index = consumeNumber(text, index);
            }
            appendDecoration(&decorations,
                             documentOffset,
                             start,
                             index - start,
                             kindForAddress(character));
            continue;
        }

        if (isNumberStart(text, index)) {
            const int start = index;
            index = consumeNumber(text, index);
            appendDecoration(&decorations,
                             documentOffset,
                             start,
                             index - start,
                             DecorationKind::SyntaxNumber);
            continue;
        }

        ++index;
    }
    return decorations;
}
