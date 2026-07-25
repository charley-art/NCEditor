#pragma once

#include "document/ChangeSet.h"
#include "state/SelectionRange.h"

#include <QString>

struct EditResult {
    ChangeSet changes;
    SelectionRange suggestedSelection;
    QString errorMessage;
    bool applied = false;
    bool hasSuggestedSelection = false;
    bool historyChanged = false;
};
