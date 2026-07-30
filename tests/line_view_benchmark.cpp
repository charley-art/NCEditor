#include "clipboard/EditorClipboard.h"
#include "io/DocumentTransfer.h"
#include "session/EditorSession.h"

#include <QAbstractItemModel>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTextStream>
#include <QThread>

#include <memory>

namespace {

LoadedDocument makeBenchmarkDocument()
{
    const int rowCount = 100000;
    const int rowsPerChunk = 10000;
    QString row = QStringLiteral(
        "N123456 G01 X123.456 Y654.321 Z12.345 F1200 ");
    row += QString(55, QLatin1Char('A'));
    row += QLatin1Char('\n');

    QString chunk;
    chunk.reserve(row.length() * rowsPerChunk);
    for (int rowIndex = 0;
         rowIndex < rowsPerChunk;
         ++rowIndex) {
        chunk += row;
    }

    LoadedDocument document;
    document.filePath =
        QStringLiteral("line-view-benchmark.nc");
    document.encoding = QStringLiteral("UTF-8");
    document.lineEnding = QStringLiteral("\n");
    for (int chunkIndex = 0;
         chunkIndex < rowCount / rowsPerChunk;
         ++chunkIndex) {
        document.chunks.append(chunk);
    }
    return document;
}

void flushUpdates()
{
    QCoreApplication::processEvents(
        QEventLoop::AllEvents);
    QCoreApplication::sendPostedEvents();
}

int roleForName(
    const QAbstractItemModel& model,
    const QByteArray& name)
{
    const QHash<int, QByteArray> roles =
        model.roleNames();
    for (auto it = roles.constBegin();
         it != roles.constEnd();
         ++it) {
        if (it.value() == name) {
            return it.key();
        }
    }
    return -1;
}

}

int main(int argc, char* argv[])
{
    QGuiApplication application(argc, argv);
    QFontDatabase::addApplicationFont(
        QStringLiteral(
            ":/fonts/OpenSans-Regular.ttf"));

    EditorClipboard clipboard;
    EditorSession session(clipboard);
    if (!session.initialize(
            makeBenchmarkDocument())) {
        QTextStream(stderr)
            << "benchmark initialization failed\n";
        return 2;
    }

    QQmlEngine engine;
    QQmlComponent component(
        &engine,
        QUrl(QStringLiteral(
            "qrc:/qml/EditorLineView.qml")));
    std::unique_ptr<QObject> object(
        component.create());
    QQuickItem* view =
        qobject_cast<QQuickItem*>(object.get());
    if (!view) {
        QTextStream(stderr)
            << component.errorString() << '\n';
        return 3;
    }

    QQuickWindow window;
    window.setGeometry(0, 0, 1180, 720);
    window.setOpacity(0.01);
    view->setParentItem(window.contentItem());
    view->setSize(QSizeF(1180.0, 720.0));
    view->setProperty(
        "session",
        QVariant::fromValue(
            static_cast<QObject*>(&session)));
    view->setProperty("editorActive", true);
    window.show();
    for (int attempt = 0;
         attempt < 100 && !window.isExposed();
         ++attempt) {
        flushUpdates();
        QThread::msleep(5);
    }
    flushUpdates();

    QAbstractItemModel* model =
        qobject_cast<QAbstractItemModel*>(
            session.lineModel());
    if (!model) {
        QTextStream(stderr)
            << "line model is unavailable\n";
        return 4;
    }
    const int documentLineRole =
        roleForName(*model, "documentLine");
    const int plainTextRole =
        roleForName(*model, "plainText");
    if (documentLineRole < 0
        || plainTextRole < 0) {
        QTextStream(stderr)
            << "line model roles are unavailable\n";
        return 5;
    }

    const int frameCount = 300;
    quint64 checksum = 1469598103934665603ULL;
    QElapsedTimer timer;
    timer.start();
    for (int frameIndex = 0;
         frameIndex < frameCount;
         ++frameIndex) {
        const qreal position =
            static_cast<qreal>(
                (frameIndex * 7919) % 100000)
            / 99999.0;
        session.lineModel()->setProperty(
            "verticalScrollPosition",
            position);
        flushUpdates();

        if (model->rowCount() <= 0) {
            return 6;
        }
        const QModelIndex first = model->index(0, 0);
        checksum ^=
            static_cast<quint64>(
                model->data(
                    first,
                    documentLineRole).toInt());
        checksum *= 1099511628211ULL;
        checksum ^=
            static_cast<quint64>(
                model->data(
                    first,
                    plainTextRole)
                    .toString()
                    .length());
        checksum *= 1099511628211ULL;
    }
    const qreal updateMilliseconds =
        timer.nsecsElapsed() / 1000000.0;

    QTextStream(stdout)
        << "frames=" << frameCount
        << " total_ms=" << updateMilliseconds
        << " checksum=" << checksum
        << '\n';
    window.hide();
    return checksum == 0 ? 7 : 0;
}
