#pragma once

#include "editing/EditorError.h"

#include <algorithm>

struct SelectionRange {
    int anchor = 0;
    int head = 0;

    int start() const
    {
        return std::min(anchor, head);
    }

    int end() const
    {
        return std::max(anchor, head);
    }

    bool isEmpty() const
    {
        return anchor == head;
    }

    int cursorOffset() const
    {
        return head;
    }
};

struct DocumentChange {
    int offset = 0;
    int removedLength = 0;
    int insertedLength = 0;
    int firstAffectedLine = 0;
    int lastAffectedLine = 0;
    int lineDelta = 0;
    bool lineStructureChanged = false;
};

struct EditResult {
    DocumentChange change;
    SelectionRange selection;
    EditorErrorCode error = EditorErrorCode::None;
    bool applied = false;
};
