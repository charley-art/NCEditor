#pragma once

#include "editing/EditTypes.h"

#include <QPair>
#include <QString>
#include <QVector>

class DocumentModel;
class UndoManager;

enum class EditDirection {
    Redo,
    Undo
};

class EditCommand {
public:
    enum class MergeKind {
        None,
        Typing,
        Backspace,
        DeleteForward
    };

    static EditCommand replace(
        const DocumentModel& document,
        int offset,
        int removedLength,
        const QString& insertedText,
        const SelectionRange& beforeSelection,
        const SelectionRange& afterSelection,
        MergeKind mergeKind = MergeKind::None);
    static EditCommand replaceAll(
        const DocumentModel& document,
        const QVector<QPair<int, int>>& ranges,
        const QString& insertedText,
        const SelectionRange& beforeSelection,
        const SelectionRange& afterSelection);

    bool isEmpty() const;
    qint64 operationQChars() const;
    const SelectionRange& selection(EditDirection direction) const;

private:
    struct TextChange {
        int oldPosition = 0;
        QString oldText;
        int newPosition = 0;
        QString newText;
    };

    bool canMergeWith(const EditCommand& next) const;
    void mergeWith(const EditCommand& next);

private:
    QVector<TextChange> m_changes;
    SelectionRange m_beforeSelection;
    SelectionRange m_afterSelection;
    MergeKind m_mergeKind = MergeKind::None;
    int m_beforeContentStateId = -1;
    int m_afterContentStateId = -1;

    friend class DocumentModel;
    friend class UndoManager;
};
