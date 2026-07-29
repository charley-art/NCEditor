#include "clipboard/EditorClipboard.h"
#include "io/DocumentTransfer.h"
#include "qmlitems/EditorViewItem.h"
#include "session/EditorSession.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QTextStream>

#include <algorithm>

namespace {

LoadedDocument makeBenchmarkDocument()
{
    const int rowCount = 100000;
    const int rowsPerChunk = 10000;
    QString row = QStringLiteral(
        "N123456 G01 X123.456 Y654.321 Z12.345 F1200 ");
    row += QString(55, QLatin1Char('A'));
    row += QLatin1Char('\n');

    QString chunkText;
    chunkText.reserve(row.length() * rowsPerChunk);
    for (int rowIndex = 0;
         rowIndex < rowsPerChunk;
         ++rowIndex) {
        chunkText += row;
    }

    LoadedDocument document;
    document.filePath = QStringLiteral("render-benchmark.nc");
    document.encoding = QStringLiteral("UTF-8");
    document.lineEnding = QStringLiteral("\n");
    document.chunks.reserve(rowCount / rowsPerChunk);
    for (int chunkIndex = 0;
         chunkIndex < rowCount / rowsPerChunk;
         ++chunkIndex) {
        document.chunks.append(chunkText);
    }
    return document;
}

void flushFrameRefresh()
{
    QCoreApplication::processEvents(QEventLoop::AllEvents);
    QCoreApplication::sendPostedEvents();
}

quint64 sampledChecksum(const QImage& image)
{
    quint64 checksum = 1469598103934665603ULL;
    for (int y = 0; y < image.height(); y += 31) {
        for (int x = 0; x < image.width(); x += 37) {
            checksum ^= static_cast<quint64>(image.pixel(x, y));
            checksum *= 1099511628211ULL;
        }
    }
    return checksum;
}

}

int main(int argc, char* argv[])
{
    QGuiApplication application(argc, argv);
    QFontDatabase::addApplicationFont(
        QStringLiteral(":/fonts/OpenSans-Regular.ttf"));

    EditorClipboard clipboard;
    EditorSession session(clipboard);
    if (!session.initialize(makeBenchmarkDocument())) {
        QTextStream(stderr)
            << "benchmark initialization failed\n";
        return 2;
    }

    EditorViewItem view;
    view.setWidth(1180.0);
    view.setHeight(720.0);
    view.setSession(&session);

    QImage target(
        1180,
        720,
        QImage::Format_ARGB32_Premultiplied);
    if (target.isNull()) {
        QTextStream(stderr)
            << "benchmark target allocation failed\n";
        return 3;
    }

    flushFrameRefresh();
    target.fill(Qt::transparent);
    {
        QPainter painter(&target);
        view.paint(&painter);
    }

    const int frameCount = 300;
    qint64 updateNanoseconds = 0;
    qint64 paintNanoseconds = 0;
    QElapsedTimer totalTimer;
    totalTimer.start();

    for (int frameIndex = 0;
         frameIndex < frameCount;
         ++frameIndex) {
        const qreal position =
            static_cast<qreal>(
                (frameIndex * 7919) % 100000)
            / 99999.0;

        QElapsedTimer phaseTimer;
        phaseTimer.start();
        session.setVerticalScrollPosition(position);
        flushFrameRefresh();
        updateNanoseconds += phaseTimer.nsecsElapsed();

        target.fill(Qt::transparent);
        phaseTimer.restart();
        {
            QPainter painter(&target);
            view.paint(&painter);
        }
        paintNanoseconds += phaseTimer.nsecsElapsed();
    }

    const qint64 totalNanoseconds =
        totalTimer.nsecsElapsed();
    const quint64 checksum = sampledChecksum(target);
    QTextStream output(stdout);
    output
        << "frames=" << frameCount
        << " update_ms="
        << updateNanoseconds / 1000000.0
        << " paint_ms="
        << paintNanoseconds / 1000000.0
        << " total_ms="
        << totalNanoseconds / 1000000.0
        << " checksum=" << checksum
        << '\n';
    return checksum == 0 ? 4 : 0;
}
