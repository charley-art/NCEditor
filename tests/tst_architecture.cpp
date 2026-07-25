#include "async/AsyncTaskService.h"
#include "commands/ReplaceCommand.h"
#include "commands/UndoManager.h"
#include "cursor/EditorCursor.h"
#include "document/DocumentModel.h"
#include "editing/EditorLimits.h"
#include "io/LoadedDocument.h"
#include "search/SearchEngine.h"
#include "session/EditorSession.h"
#include "state/SelectionRange.h"
#include "workspace/EditorWorkspace.h"

#include <QFile>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {

LoadedDocument makeLoadedDocument(const QString& text)
{
    LoadedDocument loaded;
    loaded.displayName = QStringLiteral("architecture-test.nc");
    loaded.text = text;
    loaded.lineStarts.append(0);
    for (int i = 0; i < text.length(); ++i) {
        if (text.at(i) == QLatin1Char('\n')) {
            loaded.lineStarts.append(i + 1);
        }
    }
    return loaded;
}

}

class ArchitectureTests : public QObject {
    Q_OBJECT

private slots:
    void documentCapacityRejectsOversizedInitialization();
    void sessionHasNoWorkspaceQuotaDependency();
    void shrinkingEditAlwaysSucceeds();
    void undoHistoryRemainsCommandCountBounded();
    void rendererHeaderHasNoBusinessDependencies();
    void pieceTableRemainsAQtSignalFreeStoragePrimitive();
    void documentModelOwnsStorageWithoutTextBufferFacade();
    void sessionUsesOneExplicitEditCompletionPath();
    void cursorOwnsSelectionStateUsedByCommands();
    void searchEngineReturnsDetachedResult();
    void sessionSubmitsSearchWithoutServiceLayer();
    void workspaceSerializesFileOperations();
};

void ArchitectureTests::documentCapacityRejectsOversizedInitialization()
{
    DocumentModel document;
    LoadedDocument loaded = makeLoadedDocument(QString(
        static_cast<int>(EditorLimits::MaximumDocumentMemoryBytes
                         / sizeof(QChar)) + 1,
        QLatin1Char('A')));
    QString errorMessage;
    QVERIFY(!document.initialize(std::move(loaded), &errorMessage));
    QCOMPARE(document.length(), 0);
    QVERIFY(errorMessage.contains(QStringLiteral("100 MiB")));
}

void ArchitectureTests::sessionHasNoWorkspaceQuotaDependency()
{
    const QString headerPath = QFINDTESTDATA("../src/session/EditorSession.h");
    QVERIFY2(!headerPath.isEmpty(), "EditorSession.h test data was not found");
    QFile header(headerPath);
    QVERIFY(header.open(QIODevice::ReadOnly));
    const QByteArray contents = header.readAll();
    QVERIFY(!contents.contains("WorkspaceDocumentQuota"));
    QVERIFY(!contents.contains("DocumentQuotaLease"));
    QVERIFY(!contents.contains("reserveDocumentGrowth"));
}

void ArchitectureTests::shrinkingEditAlwaysSucceeds()
{
    EditorSession session;
    session.initialize(makeLoadedDocument(QStringLiteral("12345678")));
    session.cursor()->selectRange(4, 8);

    session.deleteSelection();

    QCOMPARE(session.document()->allText(), QStringLiteral("1234"));
}

void ArchitectureTests::undoHistoryRemainsCommandCountBounded()
{
    UndoManager history;
    DocumentModel document;
    document.initialize(makeLoadedDocument(QString()));
    for (int i = 0; i < EditorLimits::MaximumUndoCommandCount + 10; ++i) {
        SelectionRange selection;
        selection.anchor = i;
        selection.head = i;
        SelectionRange after;
        after.anchor = i + 1;
        after.head = i + 1;
        history.execute(ReplaceCommand::insert(
                            i, QStringLiteral("\n"), selection, after),
                        document);
    }
    QCOMPARE(history.undoCommandCount(), EditorLimits::MaximumUndoCommandCount);
}

void ArchitectureTests::rendererHeaderHasNoBusinessDependencies()
{
    const QString headerPath = QFINDTESTDATA("../src/rendering/Renderer.h");
    QVERIFY2(!headerPath.isEmpty(), "Renderer.h test data was not found");
    QFile header(headerPath);
    QVERIFY(header.open(QIODevice::ReadOnly));
    const QByteArray contents = header.readAll();
    const QList<QByteArray> forbidden = {
        "DocumentModel", "EditorCursor", "SearchState",
        "HighlightStore", "EditorViewLayout"
    };
    for (const QByteArray& name : forbidden) {
        QVERIFY2(!contents.contains(name), name.constData());
    }
}

void ArchitectureTests::pieceTableRemainsAQtSignalFreeStoragePrimitive()
{
    const QString headerPath = QFINDTESTDATA("../src/document/PieceTable.h");
    QVERIFY2(!headerPath.isEmpty(), "PieceTable.h test data was not found");
    QFile header(headerPath);
    QVERIFY(header.open(QIODevice::ReadOnly));
    const QByteArray contents = header.readAll();
    const QList<QByteArray> forbidden = {
        "QObject", "Q_OBJECT", "signals:", "AsyncTaskService",
        "WorkspaceTaskGate", "UndoManager", "EditorSession"
    };
    for (const QByteArray& name : forbidden) {
        QVERIFY2(!contents.contains(name), name.constData());
    }
}

void ArchitectureTests::documentModelOwnsStorageWithoutTextBufferFacade()
{
    const QString headerPath = QFINDTESTDATA("../src/document/DocumentModel.h");
    QVERIFY2(!headerPath.isEmpty(), "DocumentModel.h test data was not found");
    QFile header(headerPath);
    QVERIFY(header.open(QIODevice::ReadOnly));
    const QByteArray contents = header.readAll();
    QVERIFY(!contents.contains("TextBuffer"));
    QVERIFY(contents.contains("PieceTable m_pieceTable"));
    QVERIFY(contents.contains("LineIndex m_lineIndex"));
    QVERIFY(contents.contains("friend class ReplaceCommand"));
    QVERIFY(contents.contains("friend class MultiReplaceCommand"));
}

void ArchitectureTests::sessionUsesOneExplicitEditCompletionPath()
{
    const QString sourcePath = QFINDTESTDATA("../src/session/EditorSession.cpp");
    QVERIFY2(!sourcePath.isEmpty(), "EditorSession.cpp test data was not found");
    QFile source(sourcePath);
    QVERIFY(source.open(QIODevice::ReadOnly));
    const QByteArray contents = source.readAll();
    QVERIFY(!contents.contains("&DocumentModel::changed"));
    QVERIFY(!contents.contains("executeCommand"));
    QVERIFY(!contents.contains("applyEditResult"));
    QVERIFY(!contents.contains("m_document->replace"));
    QVERIFY(contents.contains("EditorSession::applyCommand"));
    QVERIFY(contents.contains("EditorSession::finishEdit"));
}

void ArchitectureTests::cursorOwnsSelectionStateUsedByCommands()
{
    EditorSession session;
    session.initialize(makeLoadedDocument(QStringLiteral("ABCDE")));

    session.cursor()->selectRange(1, 4);
    session.insertText(QStringLiteral("X"));
    QCOMPARE(session.document()->allText(), QStringLiteral("AXE"));

    session.undo();
    QCOMPARE(session.document()->allText(), QStringLiteral("ABCDE"));
    QCOMPARE(session.cursor()->selectionStart(), 1);
    QCOMPARE(session.cursor()->selectionEnd(), 4);
}

void ArchitectureTests::searchEngineReturnsDetachedResult()
{
    SearchRequest request;
    request.query = QStringLiteral("G01");
    request.requestId = 42;
    request.snapshot.text = QStringLiteral("G00 G01 G01");
    request.snapshot.revision = 7;

    const SearchResult result = SearchEngine::search(request);

    QCOMPARE(result.requestId, 42);
    QCOMPARE(result.revision, 7);
    QCOMPARE(result.totalCount, 2);
    QCOMPARE(result.matches.at(0).offset, 4);
    QCOMPARE(result.matches.at(1).offset, 8);
}

void ArchitectureTests::sessionSubmitsSearchWithoutServiceLayer()
{
    AsyncTaskService async;
    EditorSession session(&async);
    session.initialize(makeLoadedDocument(QStringLiteral("G00 G01 G01")));
    session.findText(QStringLiteral("G01"));
    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QCOMPARE(session.searchResultCount(), 2);

    const QString headerPath = QFINDTESTDATA("../src/session/EditorSession.h");
    QFile header(headerPath);
    QVERIFY(header.open(QIODevice::ReadOnly));
    QVERIFY(!header.readAll().contains("SearchService"));
}

void ArchitectureTests::workspaceSerializesFileOperations()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString firstPath = directory.filePath(QStringLiteral("first.nc"));
    const QString secondPath = directory.filePath(QStringLiteral("second.nc"));
    for (const QString& path : { firstPath, secondPath }) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("G01\n"), static_cast<qint64>(4));
    }

    EditorWorkspace workspace;
    QSignalSpy errorSpy(&workspace, &EditorWorkspace::errorOccurred);
    workspace.openFile(firstPath);
    workspace.openFile(secondPath);

    QTRY_COMPARE_WITH_TIMEOUT(workspace.sessionCount(), 1, 5000);
    QCOMPARE(errorSpy.count(), 1);
    workspace.openFile(secondPath);
    QTRY_COMPARE_WITH_TIMEOUT(workspace.sessionCount(), 2, 5000);
}

int runArchitectureTests(int argc, char** argv)
{
    ArchitectureTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "tst_architecture.moc"
