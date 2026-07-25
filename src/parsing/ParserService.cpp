#include "parsing/ParserService.h"

#include "document/ChangeSet.h"
#include "document/DocumentModel.h"
#include "layout/VisibleTextRange.h"
#include "parsing/HighlightStore.h"

#include <algorithm>
#include <cmath>

ParserService::ParserService(QObject* parent)
    : QObject(parent)
{
}

void ParserService::attach(DocumentModel* document)
{
    m_document = document;
    if (m_store) {
        m_store->clear();
    }
}

void ParserService::attachStore(HighlightStore* store)
{
    m_store = store;
    if (m_store) {
        m_store->clear();
    }
}

void ParserService::scheduleParse(const ChangeSet& changes)
{
    if (!m_store) {
        return;
    }
    if (!m_document) {
        m_store->clear();
        emit highlightChanged();
        return;
    }

    m_store->applyChange(changes);
    emit highlightChanged();
}

void ParserService::prepareVisibleRange(const VisibleTextRange& range)
{
    if (!m_document || !m_store) {
        return;
    }

    const int firstLine = std::max(0, range.firstLine);
    const int lastLine = std::min(m_document->lineCount() - 1,
                                  std::max(firstLine, range.lastLine));
    m_store->retainLineRange(firstLine, lastLine);
    if (lastLine < firstLine) {
        return;
    }

    if (range.columnCount <= 0) {
        return;
    }
    const int firstColumn = std::max(0, range.firstColumn);
    const int columnCount = std::max(1, range.columnCount);

    for (int line = firstLine; line <= lastLine; ++line) {
        const int lineLength = m_document->lineLength(line);
        if (firstColumn >= lineLength) {
            m_store->invalidateLine(line);
            continue;
        }
        const int takeLength = std::min(columnCount, lineLength - firstColumn);
        m_store->updateVisibleText(
            line, firstColumn, m_document->lineTextRange(line, firstColumn, takeLength));
    }
}
