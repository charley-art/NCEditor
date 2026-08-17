#include "qmlitems/EditorViewItem.h"
#include "workspace/EditorWorkspace.h"

#include <QCoreApplication>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QTimer>
#include <QUrl>

int main(int argc, char* argv[])
{
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    qputenv("QSG_RENDER_LOOP", "basic");

    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("BigNC"));
    QCoreApplication::setApplicationName(QStringLiteral("BigNCFileEditor"));
    QQuickStyle::setStyle(QStringLiteral("Fusion"));
    QFontDatabase::addApplicationFont(
        QStringLiteral(":/fonts/OpenSans-Regular.ttf"));

    qmlRegisterType<EditorViewItem>("LargeEditor", 1, 0, "EditorViewItem");

    EditorWorkspace editorWorkspace;
    const bool smokeTest =
        app.arguments().contains(QStringLiteral("--smoke-test"));
    if (smokeTest) {
        editorWorkspace.createNewDocument();
    }

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("editorWorkspace"), &editorWorkspace);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));

    if (engine.rootObjects().isEmpty()) {
        return 1;
    }

    if (smokeTest) {
        QTimer::singleShot(250, &app, &QCoreApplication::quit);
    }

    return app.exec();
}
