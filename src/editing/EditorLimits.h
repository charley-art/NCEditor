#pragma once

#include <QtGlobal>

class EditorLimits final {
public:
    static constexpr qint64 MiB = 1024LL * 1024LL;
    static constexpr qint64 MaximumRawFileBytes = 100LL * MiB;
    static constexpr qint64 MaximumDocumentQChars = 48LL * 1024LL * 1024LL;
    static constexpr qint64 MaximumInteractiveQChars = 512LL * 1024LL;
    static constexpr qint64 MaximumClipboardQChars = MaximumInteractiveQChars;
    static constexpr int MaximumSearchQueryLength = 64 * 1024;
    static constexpr int MaximumLineQChars = 16 * 1024;
    static constexpr int MaximumLineCount = 5'000'000;
    static constexpr int MaximumRopeNodeCount = 100'000;
    static constexpr int MaximumUndoCommandCount = 50;

    static int maximumSelectionQChars();
    static bool interactiveOperationFits(qint64 removedQChars,
                                         qint64 insertedQChars);

private:
    EditorLimits() = delete;
};
