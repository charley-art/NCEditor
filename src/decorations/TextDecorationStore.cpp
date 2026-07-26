#include "decorations/TextDecorationStore.h"

#include <algorithm>

namespace {

int sourceKey(DecorationSource source)
{
    return static_cast<int>(source);
}

}

void TextDecorationStore::replace(
    DecorationSource source,
    int revision,
    const QVector<TextDecoration>& decorations)
{
    SourceData next;
    next.revision = revision;
    next.decorations.reserve(decorations.size());
    for (const TextDecoration& decoration : decorations) {
        if (decoration.offset >= 0 && decoration.length > 0) {
            next.decorations.append(decoration);
        }
    }
    std::sort(next.decorations.begin(), next.decorations.end(),
              [](const TextDecoration& left, const TextDecoration& right) {
                  if (left.offset != right.offset) {
                      return left.offset < right.offset;
                  }
                  return left.length < right.length;
              });
    m_sources.insert(sourceKey(source), next);
}

void TextDecorationStore::clear(DecorationSource source)
{
    m_sources.remove(sourceKey(source));
}

void TextDecorationStore::clearAll()
{
    m_sources.clear();
}

QVector<TextDecoration> TextDecorationStore::decorationsInRange(
    DecorationSource source,
    int startOffset,
    int endOffset,
    int revision) const
{
    QVector<TextDecoration> result;
    if (endOffset <= startOffset) {
        return result;
    }

    const auto sourceIt = m_sources.constFind(sourceKey(source));
    if (sourceIt == m_sources.cend() || sourceIt->revision != revision) {
        return result;
    }

    for (const TextDecoration& decoration : sourceIt->decorations) {
        if (decoration.offset >= endOffset) {
            break;
        }
        if (decoration.offset + decoration.length > startOffset) {
            result.append(decoration);
        }
    }
    return result;
}

int TextDecorationStore::decorationCount(DecorationSource source) const
{
    const auto sourceIt = m_sources.constFind(sourceKey(source));
    return sourceIt == m_sources.cend() ? 0 : sourceIt->decorations.size();
}

int TextDecorationStore::revision(DecorationSource source) const
{
    const auto sourceIt = m_sources.constFind(sourceKey(source));
    return sourceIt == m_sources.cend() ? -1 : sourceIt->revision;
}
