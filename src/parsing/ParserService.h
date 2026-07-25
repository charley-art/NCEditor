#pragma once

#include <QObject>

class DocumentModel;
class HighlightStore;
struct ChangeSet;
struct VisibleTextRange;

class ParserService : public QObject {
    Q_OBJECT

public:
    explicit ParserService(QObject* parent = nullptr);
    void attach(DocumentModel* document);
    void attachStore(HighlightStore* store);
    void scheduleParse(const ChangeSet& changes);
    void prepareVisibleRange(const VisibleTextRange& range);

signals:
    void highlightChanged();

private:
    DocumentModel* m_document = nullptr;
    HighlightStore* m_store = nullptr;
};
