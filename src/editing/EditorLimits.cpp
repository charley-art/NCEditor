#include "editing/EditorLimits.h"

#include <QChar>

#include <algorithm>
#include <limits>

constexpr qint64 EditorLimits::MiB;
constexpr qint64 EditorLimits::MaximumRawFileBytes;
constexpr qint64 EditorLimits::MaximumDocumentMemoryBytes;
constexpr qint64 EditorLimits::MaximumInteractiveOperationBytes;
constexpr int EditorLimits::MaximumLineCount;
constexpr int EditorLimits::MaximumUndoCommandCount;

qint64 EditorLimits::utf16Bytes(qint64 qcharCount)
{
    qcharCount = std::max<qint64>(0, qcharCount);
    const qint64 width = static_cast<qint64>(sizeof(QChar));
    return qcharCount > std::numeric_limits<qint64>::max() / width
        ? std::numeric_limits<qint64>::max()
        : qcharCount * width;
}

int EditorLimits::maximumSelectionQChars()
{
    return static_cast<int>(MaximumInteractiveOperationBytes / sizeof(QChar));
}

bool EditorLimits::interactiveOperationFits(qint64 removedQChars,
                                            qint64 insertedQChars)
{
    removedQChars = std::max<qint64>(0, removedQChars);
    insertedQChars = std::max<qint64>(0, insertedQChars);
    if (removedQChars > std::numeric_limits<qint64>::max() - insertedQChars) {
        return false;
    }
    return utf16Bytes(removedQChars + insertedQChars)
        <= MaximumInteractiveOperationBytes;
}
