#pragma once

#include <QtGlobal>

class EditorLimits final {
public:
    static constexpr qint64 MiB = 1024LL * 1024LL;
    static constexpr qint64 MaximumRawFileBytes = 100LL * MiB;
    static constexpr qint64 MaximumDocumentMemoryBytes = 100LL * MiB;
    static constexpr qint64 MaximumInteractiveOperationBytes = 1LL * MiB;
    static constexpr int MaximumSearchQueryLength = 64 * 1024;
    static constexpr int MaximumLineCount = 5'000'000;
    static constexpr int MaximumUndoCommandCount = 50;

    static qint64 utf16Bytes(qint64 qcharCount);
    static int maximumSelectionQChars();
    static bool interactiveOperationFits(qint64 removedQChars,
                                         qint64 insertedQChars);

private:
    EditorLimits() = delete;
};
