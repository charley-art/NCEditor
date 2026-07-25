#pragma once

#include "editing/EditResult.h"

#include <cstddef>

#include <QtGlobal>

class DocumentModel;

enum class EditDirection {
    Redo,
    Undo
};

struct EditFootprint {
    qint64 removedLength = 0;
    qint64 insertedLength = 0;
    qint64 removedLineBreaks = 0;
    qint64 insertedLineBreaks = 0;
};

class EditCommand {
public:
    virtual ~EditCommand() = default;

    virtual EditResult redo(DocumentModel& document) = 0;
    virtual EditResult undo(DocumentModel& document) = 0;
    virtual EditFootprint footprint(EditDirection direction,
                                    const DocumentModel& document) const
    {
        Q_UNUSED(direction);
        Q_UNUSED(document);
        return {};
    }
    virtual std::size_t estimatedMemoryBytes() const
    {
        return sizeof(EditCommand);
    }

    virtual bool canMergeWith(const EditCommand& other) const
    {
        Q_UNUSED(other);
        return false;
    }

    virtual void mergeWith(const EditCommand& other)
    {
        Q_UNUSED(other);
    }
};
