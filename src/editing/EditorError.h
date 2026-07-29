#pragma once

#include <QMetaType>
#include <QString>

enum class EditorErrorCode {
    None,
    NoFileSelected,
    InvalidFilePath,
    FileAlreadyOpen,
    SessionLimitReached,
    FileOperationBusy,
    TaskBusy,
    TaskServiceStopped,
    PendingConfirmationExists,
    TargetSessionMissing,
    DocumentChangedDuringSave,
    SavePathConflictsWithTarget,
    FileOpenFailed,
    FileReadFailed,
    FileWriteFailed,
    EncodingUnavailable,
    RawFileTooLarge,
    DocumentTooLarge,
    LineTooLong,
    LineLimitExceeded,
    PositionLimitExceeded,
    StorageTooFragmented,
    EmptyEdit,
    DocumentMismatch,
    OperationTooLarge,
    ReplaceAllUnavailable,
    ClipboardWriteFailed,
    WrongThread,
    TaskCanceled,
    InternalError
};

Q_DECLARE_METATYPE(EditorErrorCode)

class EditorErrorUtil {
public:
    static QString toText(EditorErrorCode code);
};
