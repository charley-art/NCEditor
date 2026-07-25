#include "io/DocumentIO.h"
#include "editing/EditorLimits.h"

#include "async/AsyncTaskService.h"

#include <QFile>
#include <QFileInfo>
#include <QCoreApplication>
#include <QSaveFile>
#include <QTextCodec>
#include <QPointer>
#include <QMetaObject>

#include <algorithm>
#include <limits>
#include <atomic>
#include <functional>
#include <memory>
#include <utility>

namespace {

const int MaxLoadReadBytes = 1024 * 1024;
const int MaxLoadedTextChunkChars = 1024 * 1024;
const int MaxSaveEncodeChars = 1024 * 1024;
const int EncodingProbeBytes = 64 * 1024;

struct EncodingChoice {
    QTextCodec* codec = nullptr;
    QString name;
    int inputBomLength = 0;
    QByteArray outputBom;
};

EncodingChoice detectEncoding(const QByteArray& probe)
{
    EncodingChoice choice;
    if (probe.startsWith("\xEF\xBB\xBF")) {
        choice.codec = QTextCodec::codecForName("UTF-8");
        choice.name = QStringLiteral("UTF-8-BOM");
        choice.inputBomLength = 3;
        choice.outputBom = QByteArray("\xEF\xBB\xBF", 3);
        return choice;
    }
    if (probe.startsWith("\xFF\xFE")) {
        choice.codec = QTextCodec::codecForName("UTF-16LE");
        choice.name = QStringLiteral("UTF-16LE");
        choice.inputBomLength = 2;
        choice.outputBom = QByteArray("\xFF\xFE", 2);
        return choice;
    }
    if (probe.startsWith("\xFE\xFF")) {
        choice.codec = QTextCodec::codecForName("UTF-16BE");
        choice.name = QStringLiteral("UTF-16BE");
        choice.inputBomLength = 2;
        choice.outputBom = QByteArray("\xFE\xFF", 2);
        return choice;
    }

    QTextCodec* utf8 = QTextCodec::codecForName("UTF-8");
    QTextCodec::ConverterState utf8State;
    if (utf8) {
        utf8->toUnicode(probe.constData(), probe.size(), &utf8State);
    }
    if (utf8 && utf8State.invalidChars == 0) {
        choice.codec = utf8;
        choice.name = QStringLiteral("UTF-8");
        return choice;
    }

    choice.codec = QTextCodec::codecForName("GB18030");
    if (choice.codec) {
        choice.name = QStringLiteral("GB18030");
        return choice;
    }
    choice.codec = QTextCodec::codecForLocale();
    choice.name = QString::fromLatin1(choice.codec->name());
    return choice;
}

EncodingChoice encodingForSave(const QString& encoding)
{
    const QString normalized = encoding.trimmed().toUpper();
    EncodingChoice choice;
    if (normalized == QStringLiteral("UTF-8-BOM")) {
        choice.codec = QTextCodec::codecForName("UTF-8");
        choice.name = QStringLiteral("UTF-8-BOM");
        choice.outputBom = QByteArray("\xEF\xBB\xBF", 3);
    } else if (normalized == QStringLiteral("UTF-16LE")) {
        choice.codec = QTextCodec::codecForName("UTF-16LE");
        choice.name = QStringLiteral("UTF-16LE");
        choice.outputBom = QByteArray("\xFF\xFE", 2);
    } else if (normalized == QStringLiteral("UTF-16BE")) {
        choice.codec = QTextCodec::codecForName("UTF-16BE");
        choice.name = QStringLiteral("UTF-16BE");
        choice.outputBom = QByteArray("\xFE\xFF", 2);
    } else if (normalized == QStringLiteral("GB18030") || normalized == QStringLiteral("GBK")) {
        choice.codec = QTextCodec::codecForName("GB18030");
        choice.name = QStringLiteral("GB18030");
    } else {
        choice.codec = QTextCodec::codecForName("UTF-8");
        choice.name = QStringLiteral("UTF-8");
    }
    return choice;
}

class LineEndingNormalizer {
public:
    void append(const QString& text, QString& output, int outputBaseOffset, QVector<int>& lineStarts)
    {
        if (!m_pendingCarriageReturn) {
            const int oldLength = output.length();
            bool sawCarriageReturn = false;
            QVector<int> lfLineStarts;
            for (int i = 0; i < text.length(); ++i) {
                const QChar ch = text.at(i);
                if (ch == QLatin1Char('\r')) {
                    sawCarriageReturn = true;
                    break;
                }
                if (ch == QLatin1Char('\n')) {
                    lfLineStarts.append(outputBaseOffset + oldLength + i + 1);
                }
            }
            if (!sawCarriageReturn) {
                output.append(text);
                if (!lfLineStarts.isEmpty()) {
                    lineStarts += lfLineStarts;
                    m_seenLf = true;
                }
                return;
            }
        }

        for (const QChar ch : text) {
            if (m_pendingCarriageReturn) {
                if (ch == QLatin1Char('\n')) {
                    output.append(QLatin1Char('\n'));
                    lineStarts.append(outputBaseOffset + output.length());
                    m_seenCrlf = true;
                    m_pendingCarriageReturn = false;
                    continue;
                }

                output.append(QLatin1Char('\n'));
                lineStarts.append(outputBaseOffset + output.length());
                m_seenCr = true;
                m_pendingCarriageReturn = false;
            }

            if (ch == QLatin1Char('\r')) {
                m_pendingCarriageReturn = true;
            } else {
                if (ch == QLatin1Char('\n')) {
                    m_seenLf = true;
                }
                output.append(ch);
                if (ch == QLatin1Char('\n')) {
                    lineStarts.append(outputBaseOffset + output.length());
                }
            }
        }
    }

    void finish(QString& output, int outputBaseOffset, QVector<int>& lineStarts)
    {
        if (!m_pendingCarriageReturn) {
            return;
        }
        output.append(QLatin1Char('\n'));
        lineStarts.append(outputBaseOffset + output.length());
        m_seenCr = true;
        m_pendingCarriageReturn = false;
    }

    QString detectedLineEnding() const
    {
        if (m_seenCrlf) {
            return QStringLiteral("\r\n");
        }
        if (m_seenCr) {
            return QStringLiteral("\r");
        }
        Q_UNUSED(m_seenLf);
        return QStringLiteral("\n");
    }

private:
    bool m_pendingCarriageReturn = false;
    bool m_seenCrlf = false;
    bool m_seenCr = false;
    bool m_seenLf = false;
};

void restoreLineEndings(QString& text, const QString& lineEnding)
{
    if (lineEnding == QStringLiteral("\n")) {
        return;
    }
    text.replace(QStringLiteral("\n"), lineEnding);
}

bool writeText(QIODevice& file,
               const QString& text,
               const QString& lineEnding,
               QString& errorMessage,
               QTextEncoder& encoder,
               const std::shared_ptr<std::atomic_bool>& cancelFlag = {})
{
    for (int offset = 0; offset < text.length(); offset += MaxSaveEncodeChars) {
        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
            return false;
        }
        QString segment = text.mid(offset, std::min(MaxSaveEncodeChars, text.length() - offset));
        restoreLineEndings(segment, lineEnding);
        const QByteArray bytes = encoder.fromUnicode(segment.constData(), segment.length());
        if (file.write(bytes) != bytes.size()) {
            errorMessage = file.errorString();
            return false;
        }
    }
    return true;
}

bool writeTextSpan(QIODevice& file,
                   const TextSpan& span,
                   const QString& lineEnding,
                   QString& errorMessage,
                   QTextEncoder& encoder,
                   const std::shared_ptr<std::atomic_bool>& cancelFlag = {})
{
    const int start = std::max(0, std::min(span.start, span.buffer.length()));
    const int length = std::max(0, std::min(span.length, span.buffer.length() - start));
    for (int offset = 0; offset < length; offset += MaxSaveEncodeChars) {
        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
            return false;
        }
        QString segment = span.buffer.mid(start + offset, std::min(MaxSaveEncodeChars, length - offset));
        restoreLineEndings(segment, lineEnding);
        const QByteArray bytes = encoder.fromUnicode(segment.constData(), segment.length());
        if (file.write(bytes) != bytes.size()) {
            errorMessage = file.errorString();
            return false;
        }
    }
    return true;
}

void flushLoadedTextChunks(LoadedDocument& document, QString& text, int& offset, bool flushAll)
{
    if (text.isEmpty() || (!flushAll && text.length() < MaxLoadedTextChunkChars)) {
        return;
    }

    // The function is called after every read, so this buffer is below two read
    // windows. Moving it avoids copying a 1 MiB prefix and shifting the tail.
    TextChunk chunk;
    chunk.offset = offset;
    offset += text.length();
    chunk.text = std::move(text);
    document.chunks.append(std::move(chunk));
    text.clear();
    text.reserve(MaxLoadedTextChunkChars);
}

using ProgressCallback = std::function<void(qreal)>;
LoadResult loadFile(const QString& filePath,
                    const std::shared_ptr<std::atomic_bool>& cancelFlag = {},
                    const ProgressCallback& progress = {})
{
    LoadResult result;
    result.document.filePath = filePath;

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        result.errorMessage = file.errorString();
        return result;
    }
    if (file.size() > EditorLimits::MaximumRawFileBytes) {
        result.errorMessage = QStringLiteral("Unable to open file: raw file size exceeds 100 MiB.");
        return result;
    }
    const qint64 totalBytes = std::max<qint64>(1, file.size());
    const qint64 estimatedChunkCount = (totalBytes + MaxLoadReadBytes - 1) / MaxLoadReadBytes + 1;
    result.document.chunks.reserve(static_cast<int>(std::min<qint64>(
        estimatedChunkCount, std::numeric_limits<int>::max())));
    qint64 consumedBytes = 0;
    if (progress) {
        progress(0.0);
    }

    const QByteArray probe = file.peek(EncodingProbeBytes);
    const EncodingChoice encoding = detectEncoding(probe);
    if (!encoding.codec) {
        result.errorMessage = QStringLiteral("No suitable text codec is available.");
        return result;
    }
    if (encoding.inputBomLength > 0 && !file.seek(encoding.inputBomLength)) {
        result.errorMessage = file.errorString();
        return result;
    }
    consumedBytes = encoding.inputBomLength;
    QTextDecoder* decoder = encoding.codec->makeDecoder(QTextCodec::IgnoreHeader);
    LineEndingNormalizer normalizer;
    QString currentChunk;
    currentChunk.reserve(MaxLoadedTextChunkChars);
    int chunkOffset = 0;
    result.document.lineStarts.append(0);

    while (!file.atEnd()) {
        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
            result.canceled = true;
            delete decoder;
            return result;
        }
        const QByteArray bytes = file.read(MaxLoadReadBytes);
        if (bytes.isEmpty() && file.error() != QFile::NoError) {
            result.errorMessage = file.errorString();
            delete decoder;
            return result;
        }
        normalizer.append(decoder->toUnicode(bytes.constData(), bytes.size()),
                          currentChunk,
                          chunkOffset,
                          result.document.lineStarts);
        flushLoadedTextChunks(result.document, currentChunk, chunkOffset, false);
        if (result.document.lineStarts.size() > EditorLimits::MaximumLineCount) {
            result.errorMessage = QStringLiteral("Unable to open file: line count exceeds 5,000,000.");
            delete decoder;
            return result;
        }
        const qint64 documentBytes = EditorLimits::utf16Bytes(
            static_cast<qint64>(chunkOffset) + currentChunk.length())
            + static_cast<qint64>(result.document.lineStarts.capacity())
                * sizeof(int) * 2
            + static_cast<qint64>(result.document.chunks.capacity()) * 256
            + 4096;
        if (documentBytes > EditorLimits::MaximumDocumentMemoryBytes) {
            result.errorMessage = QStringLiteral(
                "Unable to open file: document memory exceeds 100 MiB.");
            delete decoder;
            return result;
        }
        consumedBytes += bytes.size();
        if (progress) {
            progress(std::min<qreal>(1.0, static_cast<qreal>(consumedBytes) / totalBytes));
        }
    }

    if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
        result.canceled = true;
        delete decoder;
        return result;
    }

    normalizer.append(decoder->toUnicode("", 0),
                      currentChunk,
                      chunkOffset,
                      result.document.lineStarts);
    normalizer.finish(currentChunk, chunkOffset, result.document.lineStarts);
    flushLoadedTextChunks(result.document, currentChunk, chunkOffset, true);
    delete decoder;

    if (result.document.lineStarts.size() > EditorLimits::MaximumLineCount) {
        result.errorMessage = QStringLiteral("Unable to open file: line count exceeds 5,000,000.");
        return result;
    }
    const qint64 finalDocumentBytes = EditorLimits::utf16Bytes(chunkOffset)
        + static_cast<qint64>(result.document.lineStarts.capacity())
            * sizeof(int) * 2
        + static_cast<qint64>(result.document.chunks.capacity()) * 256
        + 4096;
    if (finalDocumentBytes > EditorLimits::MaximumDocumentMemoryBytes) {
        result.errorMessage = QStringLiteral(
            "Unable to open file: document memory exceeds 100 MiB.");
        return result;
    }

    result.document.encoding = encoding.name;
    result.document.lineEnding = normalizer.detectedLineEnding();
    result.success = true;
    if (progress) {
        progress(1.0);
    }
    return result;
}

SaveResult saveFile(const TextSnapshot& snapshot,
                    const ProgressCallback& progress = {},
                    const std::shared_ptr<std::atomic_bool>& cancelFlag = {})
{
    SaveResult result;
    result.filePath = snapshot.filePath;
    result.savedRevision = snapshot.revision;
    result.savedContentStateId = snapshot.contentStateId;

    if (snapshot.filePath.isEmpty()) {
        result.errorMessage = QStringLiteral("No file path to save.");
        return result;
    }

    QSaveFile file(snapshot.filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        result.errorMessage = file.errorString();
        return result;
    }

    const EncodingChoice encoding = encodingForSave(snapshot.encoding);
    if (!encoding.codec) {
        result.errorMessage = QStringLiteral("The document encoding is not available.");
        return result;
    }
    std::unique_ptr<QTextEncoder> encoder(encoding.codec->makeEncoder(QTextCodec::IgnoreHeader));
    if (!encoding.outputBom.isEmpty()
        && file.write(encoding.outputBom) != encoding.outputBom.size()) {
        result.errorMessage = file.errorString();
        return result;
    }

    qint64 totalChars = snapshot.text.length();
    if (!snapshot.spans.isEmpty()) {
        totalChars = 0;
        for (const TextSpan& span : snapshot.spans) {
            totalChars += std::max(0, span.length);
        }
    } else if (!snapshot.chunks.isEmpty()) {
        totalChars = 0;
        for (const TextChunk& chunk : snapshot.chunks) {
            totalChars += chunk.text.length();
        }
    }
    totalChars = std::max<qint64>(1, totalChars);
    qint64 processedChars = 0;
    if (progress) {
        progress(0.0);
    }

    auto canceled = [&]() {
        if (!cancelFlag || !cancelFlag->load(std::memory_order_relaxed)) {
            return false;
        }
        file.cancelWriting();
        result.canceled = true;
        return true;
    };

    if (canceled()) {
        return result;
    }

    if (!snapshot.spans.isEmpty()) {
        for (const TextSpan& span : snapshot.spans) {
            if (!writeTextSpan(file, span, snapshot.lineEnding, result.errorMessage, *encoder, cancelFlag)) {
                canceled();
                return result;
            }
            processedChars += std::max(0, span.length);
            if (progress) {
                progress(std::min<qreal>(1.0, static_cast<qreal>(processedChars) / totalChars));
            }
        }
    } else if (!snapshot.chunks.isEmpty()) {
        for (const TextChunk& chunk : snapshot.chunks) {
            if (!writeText(file, chunk.text, snapshot.lineEnding, result.errorMessage, *encoder, cancelFlag)) {
                canceled();
                return result;
            }
            processedChars += chunk.text.length();
            if (progress) {
                progress(std::min<qreal>(1.0, static_cast<qreal>(processedChars) / totalChars));
            }
        }
    } else {
        if (!writeText(file, snapshot.text, snapshot.lineEnding, result.errorMessage, *encoder, cancelFlag)) {
            canceled();
            return result;
        }
        processedChars = snapshot.text.length();
    }

    if (canceled()) {
        return result;
    }

    if (!file.commit()) {
        result.errorMessage = file.errorString();
        return result;
    }

    result.success = true;
    if (progress) {
        progress(1.0);
    }
    return result;
}

}

DocumentIO::DocumentIO(AsyncTaskService* async, QObject* parent)
    : QObject(parent)
    , m_async(async)
{
}

DocumentIO::~DocumentIO()
{
    cancelAllLoads();
    cancelAllSaves();
}

void DocumentIO::loadFileAsync(int operationId,
                               const QString& filePath)
{
    if (!m_async) {
        const LoadResult result = loadFileSync(filePath);
        emit loadOperationFinished(operationId, result);
        return;
    }

    const auto cancelFlag = std::make_shared<std::atomic_bool>(false);
    m_loadCancelFlags.insert(operationId, cancelFlag);
    const auto guard = std::make_shared<QPointer<DocumentIO>>(this);
    const auto lastProgressPercent = std::make_shared<std::atomic_int>(-1);
    const ProgressCallback progress = [guard, operationId, lastProgressPercent](qreal value) {
        const int percent = std::max(0, std::min(100, static_cast<int>(value * 100.0)));
        if (lastProgressPercent->exchange(percent, std::memory_order_relaxed) == percent) {
            return;
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [guard, operationId, value]() {
            if (*guard) {
                emit (*guard)->loadOperationProgress(operationId, value);
            }
        }, Qt::QueuedConnection);
    };
    m_async->submit<LoadResult>(
        QStringLiteral("load"),
        [filePath, cancelFlag, progress]() {
            return loadFile(filePath, cancelFlag, progress);
        },
        this,
        [this, operationId, cancelFlag](const LoadResult& result) {
            if (m_loadCancelFlags.value(operationId) == cancelFlag) {
                m_loadCancelFlags.remove(operationId);
            }
            emit loadOperationFinished(operationId, result);
        });
}

void DocumentIO::saveFileAsync(int operationId, const TextSnapshot& snapshot)
{
    if (!m_async) {
        const SaveResult result = saveFileSync(snapshot);
        emit saveOperationFinished(operationId, result);
        return;
    }

    const QString filePath = snapshot.filePath;
    const auto cancelFlag = std::make_shared<std::atomic_bool>(false);
    m_saveCancelFlags.insert(operationId, cancelFlag);
    const auto guard = std::make_shared<QPointer<DocumentIO>>(this);
    const auto lastProgressPercent = std::make_shared<std::atomic_int>(-1);
    const ProgressCallback progress = [guard, operationId, lastProgressPercent](qreal value) {
        const int percent = std::max(0, std::min(100, static_cast<int>(value * 100.0)));
        if (lastProgressPercent->exchange(percent, std::memory_order_relaxed) == percent) {
            return;
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [guard, operationId, value]() {
            if (*guard) {
                emit (*guard)->saveOperationProgress(operationId, value);
            }
        }, Qt::QueuedConnection);
    };
    m_async->submit<SaveResult>(
        QStringLiteral("save"),
        [snapshot, progress, cancelFlag]() { return saveFile(snapshot, progress, cancelFlag); },
        this,
        [this, operationId, cancelFlag](const SaveResult& result) {
            if (m_saveCancelFlags.value(operationId) == cancelFlag) {
                m_saveCancelFlags.remove(operationId);
            }
            emit saveOperationFinished(operationId, result);
        });
}

void DocumentIO::cancelOperation(int operationId)
{
    const auto loadFlag = m_loadCancelFlags.value(operationId);
    if (loadFlag) {
        loadFlag->store(true, std::memory_order_relaxed);
    }
    const auto saveFlag = m_saveCancelFlags.value(operationId);
    if (saveFlag) {
        saveFlag->store(true, std::memory_order_relaxed);
    }
}

void DocumentIO::cancelAllLoads()
{
    for (const auto& flag : m_loadCancelFlags) {
        if (flag) {
            flag->store(true, std::memory_order_relaxed);
        }
    }
}

void DocumentIO::cancelAllSaves()
{
    for (const auto& flag : m_saveCancelFlags) {
        if (flag) {
            flag->store(true, std::memory_order_relaxed);
        }
    }
}

LoadResult DocumentIO::loadFileSync(const QString& filePath)
{
    return loadFile(filePath);
}

SaveResult DocumentIO::saveFileSync(const TextSnapshot& snapshot)
{
    return saveFile(snapshot);
}
