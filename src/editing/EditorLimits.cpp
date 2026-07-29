#include "editing/EditorLimits.h"

#include <algorithm>
#include <limits>

constexpr qint64 EditorLimits::MiB;
constexpr qint64 EditorLimits::MaximumRawFileBytes;
constexpr qint64 EditorLimits::MaximumDocumentQChars;
constexpr qint64 EditorLimits::MaximumInteractiveQChars;
constexpr qint64 EditorLimits::MaximumClipboardQChars;
constexpr int EditorLimits::MaximumSearchQueryLength;
constexpr int EditorLimits::MaximumLineQChars;
constexpr int EditorLimits::MaximumLineCount;
constexpr int EditorLimits::MaximumRopeNodeCount;
constexpr int EditorLimits::MaximumUndoCommandCount;

int EditorLimits::maximumSelectionQChars()
{
    return static_cast<int>(MaximumInteractiveQChars);
}

bool EditorLimits::interactiveOperationFits(qint64 removedQChars,
                                            qint64 insertedQChars)
{
    removedQChars = std::max<qint64>(0, removedQChars);
    insertedQChars = std::max<qint64>(0, insertedQChars);
    if (removedQChars > std::numeric_limits<qint64>::max() - insertedQChars) {
        return false;
    }
    return removedQChars + insertedQChars <= MaximumInteractiveQChars;
}
