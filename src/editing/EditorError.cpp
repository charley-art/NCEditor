#include "editing/EditorError.h"

QString EditorErrorUtil::toText(EditorErrorCode code)
{
    switch (code) {
    case EditorErrorCode::None:
        return QString();
    case EditorErrorCode::NoFileSelected:
        return QStringLiteral("未选择文件。");
    case EditorErrorCode::InvalidFilePath:
        return QStringLiteral("文件路径无效。");
    case EditorErrorCode::FileAlreadyOpen:
        return QStringLiteral("已打开同名文件。");
    case EditorErrorCode::SessionLimitReached:
        return QStringLiteral("最多只能打开 4 个编辑窗口。");
    case EditorErrorCode::FileOperationBusy:
        return QStringLiteral("已有文件操作正在执行。");
    case EditorErrorCode::TaskBusy:
        return QStringLiteral("另一个耗时任务正在执行。");
    case EditorErrorCode::TaskServiceStopped:
        return QStringLiteral("后台任务服务已停止。");
    case EditorErrorCode::PendingConfirmationExists:
        return QStringLiteral("另一个文档操作正在等待确认。");
    case EditorErrorCode::TargetSessionMissing:
        return QStringLiteral("目标编辑窗口已不存在。");
    case EditorErrorCode::DocumentChangedDuringSave:
        return QStringLiteral("保存期间文档发生变化，后续操作已取消。");
    case EditorErrorCode::SavePathConflictsWithTarget:
        return QStringLiteral("保存路径不能与待切换的目标文件相同。");
    case EditorErrorCode::FileOpenFailed:
        return QStringLiteral("无法打开文件。");
    case EditorErrorCode::FileReadFailed:
        return QStringLiteral("读取文件失败。");
    case EditorErrorCode::FileWriteFailed:
        return QStringLiteral("写入文件失败。");
    case EditorErrorCode::EncodingUnavailable:
        return QStringLiteral("没有可用的文本编码器。");
    case EditorErrorCode::RawFileTooLarge:
        return QStringLiteral("文件大小超过 100 MiB 限制。");
    case EditorErrorCode::DocumentTooLarge:
        return QStringLiteral("文档内容超过 48 Mi 个字符限制。");
    case EditorErrorCode::LineTooLong:
        return QStringLiteral("文件格式错误：单行超过 16,384 个字符。");
    case EditorErrorCode::LineLimitExceeded:
        return QStringLiteral("文档行数超过 5,000,000 行限制。");
    case EditorErrorCode::PositionLimitExceeded:
        return QStringLiteral("文档位置超过内部索引限制。");
    case EditorErrorCode::StorageTooFragmented:
        return QStringLiteral("文档存储过于零散，操作已拒绝。");
    case EditorErrorCode::EmptyEdit:
        return QStringLiteral("没有可执行的文本修改。");
    case EditorErrorCode::DocumentMismatch:
        return QStringLiteral("文档状态与编辑命令不一致。");
    case EditorErrorCode::OperationTooLarge:
        return QStringLiteral("操作超过 524,288 个字符限制。");
    case EditorErrorCode::ReplaceAllUnavailable:
        return QStringLiteral("全部替换需要完整且仍然有效的搜索结果。");
    case EditorErrorCode::ClipboardWriteFailed:
        return QStringLiteral("无法保存选中的文本。");
    case EditorErrorCode::WrongThread:
        return QStringLiteral("操作来自错误的线程，已被拒绝。");
    case EditorErrorCode::TaskCanceled:
        return QStringLiteral("任务已取消。");
    case EditorErrorCode::InternalError:
        return QStringLiteral("编辑器内部错误。");
    }
    return QStringLiteral("编辑器内部错误。");
}
