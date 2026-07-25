#pragma once

#include "document/ChangeSet.h"
#include "document/PersistentRope.h"
#include "document/TextDocumentReader.h"
#include "io/LoadedDocument.h"
#include "io/TextSnapshot.h"

#include <QObject>
#include <QPair>
#include <QString>
#include <QVector>

#include <cstddef>
#include <functional>

struct DocumentMutationResult {
    ChangeSet changes;
    QString errorMessage;
    bool applied = false;
};

class DocumentModel : public QObject, public TextDocumentReader {
    Q_OBJECT

public:
    explicit DocumentModel(QObject* parent = nullptr);

    bool initialize(LoadedDocument loaded, QString* errorMessage = nullptr);

    int length() const override;
    int lineCount() const override;
    int revision() const;
    int savedRevision() const;
    int contentStateId() const;
    int savedContentStateId() const;
    QString filePath() const;
    QString fileName() const;
    void setFilePath(const QString& filePath);
    QString encoding() const;
    QString lineEnding() const;
    bool isDirty() const;

    QString allText() const;
    QString text(int offset, int length) const;
    TextSlice slice(int offset, int length, bool includeLineStarts = true) const;
    QString lineText(int line) const;
    QString lineTextRange(int line, int firstColumn, int maxLength) const;
    int lineStartOffset(int line) const override;
    int lineEndOffset(int line) const override;
    int lineLength(int line) const override;
    void forEachChunk(const std::function<void(int offset, const QString& text)>& visitor) const;

    int lineFromOffset(int offset) const override;
    int columnFromOffset(int offset) const override;
    int offsetFromLineColumn(int line, int column) const override;
    int lineBreakCount(int offset, int length) const;

    std::size_t estimatedMemoryBytes() const;
    TextSnapshot createSnapshot() const;
    TextSnapshot createSearchSnapshot() const;
    void markSaved(int savedRevision);
    void markSaved(int savedRevision, int savedContentStateId);
    void prepareContentState(int contentStateId);

signals:
    void changed(const ChangeSet& changes);
    void dirtyChanged();

private:
    friend class ReplaceCommand;
    friend class MultiReplaceCommand;
#ifdef QT_TESTLIB_LIB
public:
#endif
    DocumentMutationResult replace(int offset, int length, const QString& text);
    DocumentMutationResult replaceWithSlice(int offset, int length, const TextSlice& text);
    DocumentMutationResult replaceRanges(const QVector<QPair<int, int>>& ranges,
                                         const QString& text);
    DocumentMutationResult replaceRangesWithSlices(
        const QVector<QPair<int, int>>& ranges,
        const QVector<TextSlice>& texts);

private:
    int clampOffset(int offset) const;
    bool validateInitialDocument(const LoadedDocument& loaded,
                                 QString* errorMessage) const;
    bool validateCandidate(const PersistentRope& candidate,
                           bool deletionOnly,
                           QString* errorMessage) const;
    DocumentMutationResult rejectedMutation(const QString& errorMessage);

    PersistentRope m_text;
    QString m_filePath;
    QString m_displayName;
    QString m_encoding = QStringLiteral("UTF-8");
    QString m_lineEnding = QStringLiteral("\n");
    int m_revision = 0;
    int m_savedRevision = 0;
    int m_contentStateId = 0;
    int m_savedContentStateId = 0;
    int m_nextContentStateId = 1;
    int m_preparedContentStateId = -1;

    void advanceContentState();
};
