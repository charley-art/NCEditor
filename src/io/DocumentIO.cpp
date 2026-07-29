#include "io/DocumentIO.h"
#include "editing/EditorLimits.h"
#include "tasks/WorkspaceTaskManager.h"

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTextCodec>
#include <QDebug>

#include <algorithm>
#include <limits>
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
    void append(const QString& text, QString& output)
    {
        if (!m_pendingCarriageReturn) {
            const bool sawCarriageReturn =
                text.contains(QLatin1Char('\r'));
            if (!sawCarriageReturn) {
                int lineBreaks = 0;
                for (const QChar ch : text) {
                    if (ch == QLatin1Char('\n')) {
                        ++lineBreaks;
                        m_currentLineLength = 0;
                    } else {
                        noteLineCharacter();
                    }
                }
                output.append(text);
                if (lineBreaks > 0) {
                    m_lineCount += lineBreaks;
                    m_seenLf = true;
                }
                return;
            }
        }

        for (const QChar ch : text) {
            if (m_pendingCarriageReturn) {
                if (ch == QLatin1Char('\n')) {
                    output.append(QLatin1Char('\n'));
                    ++m_lineCount;
                    m_currentLineLength = 0;
                    m_seenCrlf = true;
                    m_pendingCarriageReturn = false;
                    continue;
                }

                output.append(QLatin1Char('\n'));
                ++m_lineCount;
                m_currentLineLength = 0;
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
                    ++m_lineCount;
                    m_currentLineLength = 0;
                } else {
                    noteLineCharacter();
                }
            }
        }
    }

    void finish(QString& output)
    {
        if (!m_pendingCarriageReturn) {
            return;
        }
        output.append(QLatin1Char('\n'));
        ++m_lineCount;
        m_currentLineLength = 0;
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

    int lineCount() const
    {
        return m_lineCount;
    }

    bool lineTooLong() const
    {
        return m_lineTooLong;
    }

private:
    void noteLineCharacter()
    {
        ++m_currentLineLength;
        if (m_currentLineLength > EditorLimits::MaximumLineQChars) {
            m_lineTooLong = true;
        }
    }

    int m_lineCount = 1;
    int m_currentLineLength = 0;
    bool m_lineTooLong = false;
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
               EditorErrorCode& error,
               QTextEncoder& encoder,
               TaskContext* context)
{
    for (int offset = 0; offset < text.length(); offset += MaxSaveEncodeChars) {
        if (context && context->isCanceled()) {
            return false;
        }
        QString segment = text.mid(offset, std::min(MaxSaveEncodeChars, text.length() - offset));
        restoreLineEndings(segment, lineEnding);
        const QByteArray bytes = encoder.fromUnicode(segment.constData(), segment.length());
        if (file.write(bytes) != bytes.size()) {
            qWarning() << "Unable to write document data:"
                       << file.errorString();
            error = EditorErrorCode::FileWriteFailed;
            return false;
        }
    }
    return true;
}

void flushLoadedTextChunks(LoadedDocument& document,
                           QString& text,
                           qint64& decodedLength,
                           bool flushAll)
{
    if (text.isEmpty() || (!flushAll && text.length() < MaxLoadedTextChunkChars)) {
        return;
    }

    // The function is called after every read, so this buffer is below two read
    // windows. Moving it avoids copying a 1 MiB prefix and shifting the tail.
    decodedLength += text.length();
    document.chunks.append(std::move(text));
    text.clear();
    text.reserve(MaxLoadedTextChunkChars);
}

LoadResult loadFileImpl(
    const QString& filePath,
    TaskContext* context)
{
    LoadResult result;
    result.document.filePath = filePath;

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "Unable to open document for reading:"
                   << filePath << file.errorString();
        result.error = EditorErrorCode::FileOpenFailed;
        return result;
    }
    if (file.size() > EditorLimits::MaximumRawFileBytes) {
        result.error = EditorErrorCode::RawFileTooLarge;
        return result;
    }
    const qint64 totalBytes = std::max<qint64>(1, file.size());
    const qint64 estimatedChunkCount = (totalBytes + MaxLoadReadBytes - 1) / MaxLoadReadBytes + 1;
    result.document.chunks.reserve(static_cast<int>(std::min<qint64>(
        estimatedChunkCount, std::numeric_limits<int>::max())));
    qint64 consumedBytes = 0;
    if (context) {
        context->reportProgress(0.0);
    }

    const QByteArray probe = file.peek(EncodingProbeBytes);
    const EncodingChoice encoding = detectEncoding(probe);
    if (!encoding.codec) {
        result.error = EditorErrorCode::EncodingUnavailable;
        return result;
    }
    if (encoding.inputBomLength > 0 && !file.seek(encoding.inputBomLength)) {
        qWarning() << "Unable to seek past document BOM:"
                   << filePath << file.errorString();
        result.error = EditorErrorCode::FileReadFailed;
        return result;
    }
    consumedBytes = encoding.inputBomLength;
    QTextDecoder* decoder = encoding.codec->makeDecoder(QTextCodec::IgnoreHeader);
    LineEndingNormalizer normalizer;
    QString currentChunk;
    currentChunk.reserve(MaxLoadedTextChunkChars);
    qint64 decodedLength = 0;

    while (!file.atEnd()) {
        if (context && context->isCanceled()) {
            result.canceled = true;
            delete decoder;
            return result;
        }
        const QByteArray bytes = file.read(MaxLoadReadBytes);
        if (bytes.isEmpty() && file.error() != QFile::NoError) {
            qWarning() << "Unable to read document:"
                       << filePath << file.errorString();
            result.error = EditorErrorCode::FileReadFailed;
            delete decoder;
            return result;
        }
        normalizer.append(decoder->toUnicode(bytes.constData(), bytes.size()),
                          currentChunk);
        if (normalizer.lineTooLong()) {
            result.error = EditorErrorCode::LineTooLong;
            delete decoder;
            return result;
        }
        flushLoadedTextChunks(
            result.document, currentChunk, decodedLength, false);
        if (normalizer.lineCount() > EditorLimits::MaximumLineCount) {
            result.error = EditorErrorCode::LineLimitExceeded;
            delete decoder;
            return result;
        }
        const qint64 documentQChars =
            decodedLength + currentChunk.length();
        if (documentQChars > EditorLimits::MaximumDocumentQChars) {
            result.error = EditorErrorCode::DocumentTooLarge;
            delete decoder;
            return result;
        }
        consumedBytes += bytes.size();
        if (context) {
            context->reportProgress(std::min<qreal>(
                1.0,
                static_cast<qreal>(consumedBytes) / totalBytes));
        }
    }

    if (context && context->isCanceled()) {
        result.canceled = true;
        delete decoder;
        return result;
    }

    normalizer.append(decoder->toUnicode("", 0), currentChunk);
    normalizer.finish(currentChunk);
    if (normalizer.lineTooLong()) {
        result.error = EditorErrorCode::LineTooLong;
        delete decoder;
        return result;
    }
    flushLoadedTextChunks(
        result.document, currentChunk, decodedLength, true);
    delete decoder;

    if (normalizer.lineCount() > EditorLimits::MaximumLineCount) {
        result.error = EditorErrorCode::LineLimitExceeded;
        return result;
    }
    if (decodedLength > EditorLimits::MaximumDocumentQChars) {
        result.error = EditorErrorCode::DocumentTooLarge;
        return result;
    }

    result.document.encoding = encoding.name;
    result.document.lineEnding = normalizer.detectedLineEnding();
    result.success = true;
    if (context) {
        context->reportProgress(1.0);
    }
    return result;
}

SaveResult saveFileImpl(
    const TextSnapshot& snapshot,
    TaskContext* context)
{
    SaveResult result;
    result.filePath = snapshot.filePath;
    result.savedRevision = snapshot.revision;
    result.savedContentStateId = snapshot.contentStateId;

    if (snapshot.filePath.isEmpty()) {
        result.error = EditorErrorCode::InvalidFilePath;
        return result;
    }

    QSaveFile file(snapshot.filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qWarning() << "Unable to open document for writing:"
                   << snapshot.filePath << file.errorString();
        result.error = EditorErrorCode::FileOpenFailed;
        return result;
    }

    const EncodingChoice encoding = encodingForSave(snapshot.encoding);
    if (!encoding.codec) {
        result.error = EditorErrorCode::EncodingUnavailable;
        return result;
    }
    std::unique_ptr<QTextEncoder> encoder(encoding.codec->makeEncoder(QTextCodec::IgnoreHeader));
    if (!encoding.outputBom.isEmpty()
        && file.write(encoding.outputBom) != encoding.outputBom.size()) {
        qWarning() << "Unable to write document BOM:"
                   << snapshot.filePath << file.errorString();
        result.error = EditorErrorCode::FileWriteFailed;
        return result;
    }

    qint64 totalChars = snapshot.content.length();
    totalChars = std::max<qint64>(1, totalChars);
    qint64 processedChars = 0;
    if (context) {
        context->reportProgress(0.0);
    }

    auto canceled = [&]() {
        if (!context || !context->isCanceled()) {
            return false;
        }
        file.cancelWriting();
        result.canceled = true;
        return true;
    };

    if (canceled()) {
        return result;
    }

    bool writeFailed = false;
    snapshot.content.forEachChunk(
        [&](int, const QString& text) {
            if (writeFailed || canceled()) {
                return;
            }
            if (!writeText(file, text, snapshot.lineEnding,
                           result.error, *encoder, context)) {
                writeFailed = true;
                return;
            }
            processedChars += text.length();
            if (context) {
                context->reportProgress(std::min<qreal>(
                    1.0, static_cast<qreal>(processedChars) / totalChars));
            }
        });
    if (writeFailed) {
        canceled();
        return result;
    }

    if (canceled()) {
        return result;
    }

    if (!file.commit()) {
        qWarning() << "Unable to commit saved document:"
                   << snapshot.filePath << file.errorString();
        result.error = EditorErrorCode::FileWriteFailed;
        return result;
    }

    result.success = true;
    if (context) {
        context->reportProgress(1.0);
    }
    return result;
}

}

LoadResult DocumentIO::loadFile(
    const QString& filePath,
    TaskContext* context)
{
    return loadFileImpl(filePath, context);
}

SaveResult DocumentIO::saveFile(
    const TextSnapshot& snapshot,
    TaskContext* context)
{
    return saveFileImpl(snapshot, context);
}

LoadResult DocumentIO::loadFileSync(const QString& filePath)
{
    return loadFileImpl(filePath, nullptr);
}

SaveResult DocumentIO::saveFileSync(const TextSnapshot& snapshot)
{
    return saveFileImpl(snapshot, nullptr);
}
