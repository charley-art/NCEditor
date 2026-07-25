#include "qmlitems/EditorViewItem.h"
#include "workspace/EditorWorkspace.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QTimer>
#include <QUrl>

int main(int argc, char* argv[])
{
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);

    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("BigNC"));
    QCoreApplication::setApplicationName(QStringLiteral("BigNCFileEditor"));
    QQuickStyle::setStyle(QStringLiteral("Fusion"));

    qmlRegisterType<EditorViewItem>("LargeEditor", 1, 0, "EditorViewItem");

    EditorWorkspace editorWorkspace;

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("editorWorkspace"), &editorWorkspace);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));

    if (engine.rootObjects().isEmpty()) {
        return 1;
    }

    if (app.arguments().contains(QStringLiteral("--smoke-test"))) {
        QTimer::singleShot(250, &app, &QCoreApplication::quit);
    }

    return app.exec();
}
