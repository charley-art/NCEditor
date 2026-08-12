#include "commands/EditCommand.h"
#include "commands/UndoManager.h"
#include "cursor/EditorCursor.h"
#include "document/DocumentModel.h"
#include "document/PersistentRope.h"
#include "editing/EditorLimits.h"
#include "editing/EditorError.h"
#include "io/DocumentTransfer.h"
#include "search/CurrentFindSession.h"
#include "search/SearchEngine.h"
#include "session/EditorSession.h"
#include "tasks/WorkspaceTaskManager.h"
#include "editing/EditTypes.h"
#include "workspace/EditorWorkspace.h"

#include <QFile>
#include <QDirIterator>
#include <QFileInfo>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {

LoadedDocument makeLoadedDocument(const QString& text)
{
    LoadedDocument loaded;
    loaded.displayName = QStringLiteral("architecture-test.nc");
    if (!text.isEmpty()) {
        loaded.chunks.append(text);
    }
    return loaded;
}

}

class ArchitectureTests : public QObject {
    Q_OBJECT

private slots:
    void documentCapacityRejectsOversizedInitialization();
    void sessionHasNoWorkspaceQuotaDependency();
    void workspaceOwnsBoundedInternalClipboard();
    void coreHasNoMemoryEstimationApi();
    void ropeChunkBuildReleasesConsumedSourceText();
    void shrinkingEditAlwaysSucceeds();
    void undoHistoryRemainsCommandCountBounded();
    void editCommandDoesNotMutateUntilExecuted();
    void failedCommandLeavesDocumentAndHistoryUnchanged();
    void failedRedoStaysAvailable();
    void lineWindowModelHasBoundedPresentationResponsibility();
    void qmlViewUsesNativeWindowedComponents();
    void qmlEditMenuIsFixedAndAlwaysAvailable();
    void qmlFontScalingStateIsPaneLocal();
    void selectionIsDirectViewGesture();
    void sessionHasNoCustomRenderPipeline();
    void runtimeBuildExcludesLegacyViewLayout();
    void runtimeBuildExcludesPaintedEditor();
    void mainDoesNotRegisterPaintedEditor();
    void persistentRopeRemainsAQtSignalFreeStoragePrimitive();
    void persistentRopeDoesNotCacheViewGeometry();
    void parserReturnsDetachedDecorations();
    void documentModelOwnsStorageWithoutTextBufferFacade();
    void documentModelOwnsUndoHistory();
    void sessionUsesOneExplicitEditCompletionPath();
    void cursorOwnsSelectionStateUsedByCommands();
    void searchEngineReturnsDetachedResult();
    void currentFindSessionOwnsSearchOrchestration();
    void findCoordinatorDoesNotDependOnEditorImplementation();
    void taskManagerHasNoBusinessAlgorithmDependencies();
    void documentIOIsSynchronousWorkerAlgorithm();
    void workspaceUsesSingleOperationState();
    void workspaceSerializesFileOperations();
    void runtimeSourcesDoNotUseProcessTerminatingAssertions();
};

void ArchitectureTests::documentCapacityRejectsOversizedInitialization()
{
    DocumentModel document;
    QString oversized;
    oversized.reserve(
        static_cast<int>(EditorLimits::MaximumDocumentQChars) + 1);
    const QString row(
        EditorLimits::MaximumLineQChars,
        QLatin1Char('A'));
    while (oversized.length()
           <= EditorLimits::MaximumDocumentQChars) {
        oversized += row;
        oversized += QLatin1Char('\n');
    }
    LoadedDocument loaded =
        makeLoadedDocument(std::move(oversized));
    const EditorErrorCode error =
        document.initialize(std::move(loaded));
    QCOMPARE(error, EditorErrorCode::DocumentTooLarge);
    QCOMPARE(document.length(), 0);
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

void ArchitectureTests::workspaceOwnsBoundedInternalClipboard()
{
    const QString workspacePath =
        QFINDTESTDATA("../src/workspace/EditorWorkspace.h");
    const QString sessionPath =
        QFINDTESTDATA("../src/session/EditorSession.cpp");
    QVERIFY(!workspacePath.isEmpty());
    QVERIFY(!sessionPath.isEmpty());

    QFile workspace(workspacePath);
    QVERIFY(workspace.open(QIODevice::ReadOnly));
    const QByteArray workspaceContents = workspace.readAll();
    QVERIFY(workspaceContents.contains("EditorClipboard m_clipboard"));

    QFile session(sessionPath);
    QVERIFY(session.open(QIODevice::ReadOnly));
    const QByteArray sessionContents = session.readAll();
    QVERIFY(sessionContents.contains("EditorClipboard"));
    QVERIFY(!sessionContents.contains("QClipboard"));
    QVERIFY(!sessionContents.contains("QMimeData"));
    QVERIFY(!sessionContents.contains("TextSliceMimeData"));
    QVERIFY(!sessionContents.contains("pasteFromClipboard"));
}

void ArchitectureTests::coreHasNoMemoryEstimationApi()
{
    const QStringList paths = {
        QFINDTESTDATA("../src/document/PersistentRope.h"),
        QFINDTESTDATA("../src/document/DocumentModel.h"),
        QFINDTESTDATA("../src/commands/EditCommand.h"),
        QFINDTESTDATA("../src/commands/UndoManager.h")
    };
    for (const QString& path : paths) {
        QVERIFY2(!path.isEmpty(), "Core header test data was not found");
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray contents = file.readAll();
        QVERIFY2(!contents.contains("estimatedMemoryBytes"),
                 qPrintable(path));
        QVERIFY2(!contents.contains("MemoryBytes"), qPrintable(path));
    }
}

void ArchitectureTests::ropeChunkBuildReleasesConsumedSourceText()
{
    const QString sourcePath =
        QFINDTESTDATA("../src/document/PersistentRope.cpp");
    QVERIFY(!sourcePath.isEmpty());
    QFile source(sourcePath);
    QVERIFY(source.open(QIODevice::ReadOnly));
    const QByteArray contents = source.readAll();
    QVERIFY(contents.contains("QString().swap(chunk)"));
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
        history.execute(EditCommand::replace(
                            document,
                            i,
                            0,
                            QStringLiteral("\n"),
                            selection,
                            after),
                        document);
    }
    QCOMPARE(history.undoCommandCount(), EditorLimits::MaximumUndoCommandCount);
}

void ArchitectureTests::editCommandDoesNotMutateUntilExecuted()
{
    DocumentModel document;
    document.initialize(makeLoadedDocument(QStringLiteral("ABCDE")));
    SelectionRange before;
    before.anchor = 1;
    before.head = 2;
    SelectionRange after;
    after.anchor = 2;
    after.head = 2;

    EditCommand command = EditCommand::replace(
        document, 1, 1, QStringLiteral("X"), before, after);
    QCOMPARE(document.allText(), QStringLiteral("ABCDE"));

    UndoManager history;
    QVERIFY(history.execute(std::move(command), document).applied);
    QCOMPARE(document.allText(), QStringLiteral("AXCDE"));
}

void ArchitectureTests::failedCommandLeavesDocumentAndHistoryUnchanged()
{
    DocumentModel document;
    document.initialize(makeLoadedDocument(QStringLiteral("ABCDE")));
    SelectionRange selection;
    EditCommand stale = EditCommand::replace(
        document, 1, 1, QStringLiteral("X"), selection, selection);

    UndoManager externalHistory;
    QVERIFY(externalHistory.execute(
        EditCommand::replace(document,
                             1,
                             1,
                             QStringLiteral("Y"),
                             selection,
                             selection),
        document).applied);
    const int revisionBefore = document.revision();

    UndoManager history;
    const EditResult result = history.execute(std::move(stale), document);
    QVERIFY(!result.applied);
    QCOMPARE(document.allText(), QStringLiteral("AYCDE"));
    QCOMPARE(document.revision(), revisionBefore);
    QCOMPARE(history.undoCommandCount(), 0);
    QCOMPARE(history.redoCommandCount(), 0);
}

void ArchitectureTests::failedRedoStaysAvailable()
{
    DocumentModel document;
    document.initialize(makeLoadedDocument(QStringLiteral("ABCDE")));
    SelectionRange selection;
    UndoManager history;
    QVERIFY(history.execute(
        EditCommand::replace(document,
                             1,
                             1,
                             QStringLiteral("X"),
                             selection,
                             selection),
        document).applied);
    QVERIFY(history.undo(document).applied);

    UndoManager externalHistory;
    QVERIFY(externalHistory.execute(
        EditCommand::replace(document,
                             1,
                             1,
                             QStringLiteral("Y"),
                             selection,
                             selection),
        document).applied);

    QVERIFY(!history.redo(document).applied);
    QCOMPARE(document.allText(), QStringLiteral("AYCDE"));
    QCOMPARE(history.undoCommandCount(), 0);
    QCOMPARE(history.redoCommandCount(), 1);
}

void ArchitectureTests::lineWindowModelHasBoundedPresentationResponsibility()
{
    const QString headerPath =
        QFINDTESTDATA("../src/presentation/EditorLineWindowModel.h");
    QVERIFY2(!headerPath.isEmpty(),
             "EditorLineWindowModel.h test data was not found");
    QFile header(headerPath);
    QVERIFY(header.open(QIODevice::ReadOnly));
    const QByteArray contents = header.readAll();
    const QList<QByteArray> forbidden = {
        "QQuickItem", "QQuickPaintedItem", "QPainter",
        "QTextDocument", "WorkspaceTaskManager",
        "CurrentFindSession", "EditorWorkspace",
        "EditorViewLayout", "QFont", "QTextLayout"
    };
    for (const QByteArray& name : forbidden) {
        QVERIFY2(!contents.contains(name), name.constData());
    }
    QVERIFY(contents.contains("QAbstractListModel"));
    QVERIFY(contents.contains("QVector<LineData> m_lines"));
    QVERIFY(contents.contains(
        "const TextDocumentReader& m_document"));
    QVERIFY(contents.contains("qreal m_scrollY"));
}

void ArchitectureTests::qmlViewUsesNativeWindowedComponents()
{
    const QString qmlPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    QVERIFY2(!qmlPath.isEmpty(),
             "EditorLineView.qml test data was not found");
    QFile qml(qmlPath);
    QVERIFY(qml.open(QIODevice::ReadOnly));
    const QByteArray contents = qml.readAll();
    QVERIFY(contents.contains("ListView {"));
    QVERIFY(contents.contains("model: root.session"));
    QVERIFY(contents.contains("TextEdit {"));
    QVERIFY(contents.contains("objectName: \"activeEditor\""));
    QVERIFY(contents.contains("cacheBuffer: height"));
    QVERIFY(contents.contains("positionToRectangle"));
    QVERIFY(contents.contains("cursorRectangle"));
    QVERIFY(contents.contains("contentWidth"));
    QVERIFY(contents.contains("PinchArea {"));
    QVERIFY(contents.contains("fontSizeRequested"));
    QVERIFY(contents.contains(
        "setViewportMetricsAround"));
    QVERIFY(contents.contains(
        "session.lineModel.setViewportMetrics"));
    QVERIFY(contents.contains(
        "session.lineModel.scrollByPixels"));
    QVERIFY(contents.contains("TextEdit.PlainText"));
    QVERIFY(!contents.contains("EditorViewItem"));
    QVERIFY(!contents.contains("Canvas"));
    QVERIFY(!contents.contains("TextEdit.RichText"));
    QVERIFY(contents.contains("selectionIncludesNewline"));
}

void ArchitectureTests::qmlEditMenuIsFixedAndAlwaysAvailable()
{
    const QString panePath =
        QFINDTESTDATA("../qml/EditorPane.qml");
    const QString lineViewPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    const QString menuPath =
        QFINDTESTDATA("../qml/FloatingActionMenu.qml");
    QVERIFY(!panePath.isEmpty());
    QVERIFY(!lineViewPath.isEmpty());
    QVERIFY(!menuPath.isEmpty());

    QFile paneFile(panePath);
    QFile lineViewFile(lineViewPath);
    QFile menuFile(menuPath);
    QVERIFY(paneFile.open(QIODevice::ReadOnly));
    QVERIFY(lineViewFile.open(QIODevice::ReadOnly));
    QVERIFY(menuFile.open(QIODevice::ReadOnly));
    const QByteArray paneContents = paneFile.readAll();
    const QByteArray lineViewContents = lineViewFile.readAll();
    const QByteArray menuContents = menuFile.readAll();

    QVERIFY(paneContents.contains(
        "visible: !!root.sessionObject"));
    QVERIFY(!paneContents.contains("onLongPressed"));
    QVERIFY(!paneContents.contains("closeMenuAction"));
    QVERIFY(!paneContents.contains("handleAction"));
    QVERIFY(!lineViewContents.contains("onPressAndHold"));
    QVERIFY(!lineViewContents.contains("signal longPressed"));
    QVERIFY(!menuContents.contains("onDragged"));
    QVERIFY(!menuContents.contains("handle:"));
}


void ArchitectureTests::qmlFontScalingStateIsPaneLocal()
{
    const QString mainPath =
        QFINDTESTDATA("../qml/Main.qml");
    const QString workspaceViewPath =
        QFINDTESTDATA("../qml/EditorWorkspaceView.qml");
    const QString panePath =
        QFINDTESTDATA("../qml/EditorPane.qml");
    QVERIFY(!mainPath.isEmpty());
    QVERIFY(!workspaceViewPath.isEmpty());
    QVERIFY(!panePath.isEmpty());

    QFile mainFile(mainPath);
    QFile workspaceViewFile(workspaceViewPath);
    QFile paneFile(panePath);
    QVERIFY(mainFile.open(QIODevice::ReadOnly));
    QVERIFY(workspaceViewFile.open(QIODevice::ReadOnly));
    QVERIFY(paneFile.open(QIODevice::ReadOnly));
    const QByteArray mainContents = mainFile.readAll();
    const QByteArray workspaceViewContents =
        workspaceViewFile.readAll();
    const QByteArray paneContents = paneFile.readAll();

    QVERIFY(!mainContents.contains(
        "property int editorFontPixelSize"));
    QVERIFY(mainContents.contains(
        "increaseActiveEditorFontSize"));
    QVERIFY(mainContents.contains(
        "decreaseActiveEditorFontSize"));
    QVERIFY(workspaceViewContents.contains(
        "paneRepeater.itemAt(index)"));
    QVERIFY(paneContents.contains(
        "property int editorFontPixelSize: 18"));
    QVERIFY(paneContents.contains(
        "root.setEditorFontPixelSize(pixelSize)"));
}

void ArchitectureTests::selectionIsDirectViewGesture()
{
    const QString sessionPath =
        QFINDTESTDATA("../src/session/EditorSession.h");
    const QString panePath =
        QFINDTESTDATA("../qml/EditorPane.qml");
    const QString lineViewPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    QVERIFY(!sessionPath.isEmpty());
    QVERIFY(!panePath.isEmpty());
    QVERIFY(!lineViewPath.isEmpty());

    QFile sessionFile(sessionPath);
    QFile paneFile(panePath);
    QFile lineViewFile(lineViewPath);
    QVERIFY(sessionFile.open(QIODevice::ReadOnly));
    QVERIFY(paneFile.open(QIODevice::ReadOnly));
    QVERIFY(lineViewFile.open(QIODevice::ReadOnly));
    const QByteArray sessionContents = sessionFile.readAll();
    const QByteArray paneContents = paneFile.readAll();
    const QByteArray lineViewContents = lineViewFile.readAll();

    QVERIFY(!sessionContents.contains("multiSelectMode"));
    QVERIFY(sessionContents.contains("submitActiveLineText"));
    QVERIFY(!paneContents.contains("selectAction"));
    QVERIFY(!paneContents.contains("selectionMode"));
    QVERIFY(paneContents.contains(
        "onSessionObjectChanged: {"));
    QVERIFY(paneContents.contains(
        "sessionObject.clearSelection()"));
    QVERIFY(!lineViewContents.contains("selectionMode"));
    QVERIFY(lineViewContents.contains(
        "root.dragSelecting ="));
    QVERIFY(lineViewContents.contains(
        "&& root.session.enabled"));
    QVERIFY(lineViewContents.contains(
        "readOnly: !root.session"));
}

void ArchitectureTests::sessionHasNoCustomRenderPipeline()
{
    const QString headerPath =
        QFINDTESTDATA("../src/session/EditorSession.h");
    QVERIFY(!headerPath.isEmpty());

    QFile header(headerPath);
    QVERIFY(header.open(QIODevice::ReadOnly));
    const QByteArray contents = header.readAll();
    QVERIFY(contents.contains(
        "std::unique_ptr<EditorLineWindowModel> m_lineModel"));
    QVERIFY(!contents.contains("RenderFrame"));
    QVERIFY(!contents.contains("Renderer"));
    QVERIFY(!contents.contains("buildRenderFrame"));
    QVERIFY(!contents.contains("setPreeditText"));
    QVERIFY(!contents.contains("EditorViewLayout"));
    QVERIFY(!contents.contains("frameInvalidated"));
    QVERIFY(!contents.contains("horizontalScrollPixels"));
    QVERIFY(!contents.contains("setViewportGeometry"));
}

void ArchitectureTests::runtimeBuildExcludesLegacyViewLayout()
{
    const QStringList buildFiles = {
        QFINDTESTDATA("../CMakeLists.txt"),
        QFINDTESTDATA("../editor_core.pri")
    };
    for (const QString& path : buildFiles) {
        QVERIFY(!path.isEmpty());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray contents = file.readAll();
        QVERIFY2(
            !contents.contains("EditorViewLayout"),
            qPrintable(path));
    }
}

void ArchitectureTests::runtimeBuildExcludesPaintedEditor()
{
    const QStringList buildFiles = {
        QFINDTESTDATA("../CMakeLists.txt"),
        QFINDTESTDATA("../editor_core.pri")
    };
    for (const QString& path : buildFiles) {
        QVERIFY(!path.isEmpty());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray contents = file.readAll();
        QVERIFY2(!contents.contains("EditorViewItem"),
                 qPrintable(path));
        QVERIFY2(!contents.contains("RenderFrame"),
                 qPrintable(path));
        QVERIFY2(!contents.contains("Renderer.cpp"),
                 qPrintable(path));
    }
}

void ArchitectureTests::mainDoesNotRegisterPaintedEditor()
{
    const QString mainPath =
        QFINDTESTDATA("../src/main.cpp");
    QVERIFY(!mainPath.isEmpty());
    QFile file(mainPath);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray contents = file.readAll();
    QVERIFY(!contents.contains("qmlRegisterType"));
    QVERIFY(!contents.contains("EditorViewItem"));
    QVERIFY(!contents.contains("QSG_RENDER_LOOP"));
}

void ArchitectureTests::persistentRopeRemainsAQtSignalFreeStoragePrimitive()
{
    const QString headerPath = QFINDTESTDATA("../src/document/PersistentRope.h");
    QVERIFY2(!headerPath.isEmpty(), "PersistentRope.h test data was not found");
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

void ArchitectureTests::persistentRopeDoesNotCacheViewGeometry()
{
    const QStringList paths = {
        QFINDTESTDATA("../src/document/PersistentRope.h"),
        QFINDTESTDATA("../src/document/PersistentRope.cpp")
    };
    for (const QString& path : paths) {
        QVERIFY(!path.isEmpty());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray contents = file.readAll();
        QVERIFY2(!contents.contains("DisplayCell"), qPrintable(path));
        QVERIFY2(!contents.contains("TextDisplay"), qPrintable(path));
        QVERIFY2(!contents.contains("QFont"), qPrintable(path));
        QVERIFY2(!contents.contains("QTextLayout"), qPrintable(path));
    }
}

void ArchitectureTests::parserReturnsDetachedDecorations()
{
    const QString headerPath =
        QFINDTESTDATA("../src/parsing/ParserService.h");
    QVERIFY(!headerPath.isEmpty());
    QFile header(headerPath);
    QVERIFY(header.open(QIODevice::ReadOnly));
    const QByteArray contents = header.readAll();
    QVERIFY(contents.contains("QVector<TextDecoration>"));
    QVERIFY(!contents.contains("TextDecorationStore"));
    QVERIFY(!contents.contains("QObject"));
}

void ArchitectureTests::documentModelOwnsStorageWithoutTextBufferFacade()
{
    const QString headerPath = QFINDTESTDATA("../src/document/DocumentModel.h");
    QVERIFY2(!headerPath.isEmpty(), "DocumentModel.h test data was not found");
    QFile header(headerPath);
    QVERIFY(header.open(QIODevice::ReadOnly));
    const QByteArray contents = header.readAll();
    QVERIFY(!contents.contains("TextBuffer"));
    QVERIFY(contents.contains("PersistentRope m_text"));
    QVERIFY(!contents.contains("PieceTable"));
    QVERIFY(!contents.contains("LineIndex"));
    QVERIFY(contents.contains("friend class UndoManager"));
    QVERIFY(contents.contains("applyCommand"));
    QVERIFY(!contents.contains("replaceWithSlice"));
}

void ArchitectureTests::documentModelOwnsUndoHistory()
{
    const QString documentPath =
        QFINDTESTDATA("../src/document/DocumentModel.h");
    const QString sessionPath =
        QFINDTESTDATA("../src/session/EditorSession.h");
    QVERIFY(!documentPath.isEmpty());
    QVERIFY(!sessionPath.isEmpty());

    QFile document(documentPath);
    QVERIFY(document.open(QIODevice::ReadOnly));
    const QByteArray documentContents = document.readAll();
    QVERIFY(documentContents.contains(
        "std::unique_ptr<UndoManager> m_undoManager"));
    QVERIFY(documentContents.contains(
        "EditResult execute(EditCommand command)"));
    QVERIFY(documentContents.contains("EditResult undo()"));
    QVERIFY(documentContents.contains("EditResult redo()"));

    QFile session(sessionPath);
    QVERIFY(session.open(QIODevice::ReadOnly));
    const QByteArray sessionContents = session.readAll();
    QVERIFY(!sessionContents.contains("UndoManager"));
}

void ArchitectureTests::sessionUsesOneExplicitEditCompletionPath()
{
    const QString sourcePath = QFINDTESTDATA("../src/session/EditorSession.cpp");
    QVERIFY2(!sourcePath.isEmpty(), "EditorSession.cpp test data was not found");
    QFile source(sourcePath);
    QVERIFY(source.open(QIODevice::ReadOnly));
    const QByteArray contents = source.readAll();
    QCOMPARE(contents.count("&DocumentModel::changed"), 1);
    QVERIFY(contents.indexOf("&DocumentModel::changed")
            < contents.indexOf("EditorSession::EditorSession"));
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
    request.snapshot.content =
        PersistentRope::fromText(QStringLiteral("G00 G01 G01")).snapshot();
    request.snapshot.revision = 7;

    const SearchResult result = SearchEngine::findAll(request);

    QCOMPARE(result.revision, 7);
    QCOMPARE(result.matches.size(), 2);
    QCOMPARE(result.matches.at(0).offset, 4);
    QCOMPARE(result.matches.at(1).offset, 8);
}

void ArchitectureTests::currentFindSessionOwnsSearchOrchestration()
{
    WorkspaceTaskManager tasks;
    EditorSession session;
    session.initialize(makeLoadedDocument(QStringLiteral("G00 G01 G01")));
    CurrentFindSession findSession(&tasks);
    QVERIFY(findSession.bindTarget(session.findTargetForTests()));

    findSession.findText(QStringLiteral("G01"));
    QTRY_VERIFY_WITH_TIMEOUT(!findSession.isLoading(), 5000);
    QCOMPARE(findSession.searchResultCount(), 2);

    const QString headerPath = QFINDTESTDATA("../src/session/EditorSession.h");
    QFile header(headerPath);
    QVERIFY(header.open(QIODevice::ReadOnly));
    const QByteArray contents = header.readAll();
    QVERIFY(!contents.contains("SearchService"));
    QVERIFY(!contents.contains("WorkspaceTaskManager"));
    QVERIFY(!contents.contains("PendingSearch"));
    QVERIFY(!contents.contains("findText("));
}

void ArchitectureTests::findCoordinatorDoesNotDependOnEditorImplementation()
{
    const QStringList paths = {
        QFINDTESTDATA("../src/search/CurrentFindSession.h"),
        QFINDTESTDATA("../src/search/CurrentFindSession.cpp")
    };
    const QList<QByteArray> forbidden = {
        "EditorSession",
        "DocumentModel",
        "EditorCursor",
        "EditorViewLayout",
        "Renderer"
    };

    for (const QString& path : paths) {
        QVERIFY2(!path.isEmpty(), "CurrentFindSession test data was not found");
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray contents = file.readAll();
        for (const QByteArray& name : forbidden) {
            QVERIFY2(!contents.contains(name), name.constData());
        }
    }
}

void ArchitectureTests::taskManagerHasNoBusinessAlgorithmDependencies()
{
    const QStringList paths = {
        QFINDTESTDATA("../src/tasks/WorkspaceTaskManager.h"),
        QFINDTESTDATA("../src/tasks/WorkspaceTaskManager.cpp")
    };
    for (const QString& path : paths) {
        QVERIFY(!path.isEmpty());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray contents = file.readAll();
        QVERIFY(!contents.contains("SearchEngine"));
        QVERIFY(!contents.contains("DocumentIO"));
        QVERIFY(!contents.contains("DocumentModel"));
        QVERIFY(!contents.contains("EditorSession"));
    }
}

void ArchitectureTests::documentIOIsSynchronousWorkerAlgorithm()
{
    const QString headerPath =
        QFINDTESTDATA("../src/io/DocumentIO.h");
    QVERIFY(!headerPath.isEmpty());
    QFile header(headerPath);
    QVERIFY(header.open(QIODevice::ReadOnly));
    const QByteArray contents = header.readAll();
    QVERIFY(!contents.contains("QObject"));
    QVERIFY(!contents.contains("Q_OBJECT"));
    QVERIFY(!contents.contains("signals:"));
    QVERIFY(!contents.contains("AsyncTaskService"));
    QVERIFY(contents.contains("TaskContext* context"));
}

void ArchitectureTests::workspaceUsesSingleOperationState()
{
    const QString headerPath =
        QFINDTESTDATA("../src/workspace/EditorWorkspace.h");
    QVERIFY(!headerPath.isEmpty());
    QFile header(headerPath);
    QVERIFY(header.open(QIODevice::ReadOnly));
    const QByteArray contents = header.readAll();
    QVERIFY(contents.contains("struct WorkspaceOperation"));
    QVERIFY(contents.contains(
        "std::unique_ptr<WorkspaceOperation> m_operation"));
    QVERIFY(!contents.contains("struct PendingFileOperation"));
    QVERIFY(!contents.contains("struct PendingSessionAction"));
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
    workspace.openAdditionalFile(secondPath);
    QTRY_COMPARE_WITH_TIMEOUT(workspace.sessionCount(), 2, 5000);
}

void ArchitectureTests::runtimeSourcesDoNotUseProcessTerminatingAssertions()
{
    const QString sourceRoot = QFINDTESTDATA("../src");
    QVERIFY2(
        QFileInfo(sourceRoot).isDir(),
        qPrintable(sourceRoot));

    QDirIterator files(
        sourceRoot,
        QStringList() << QStringLiteral("*.h")
                      << QStringLiteral("*.cpp"),
        QDir::Files,
        QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const QString filePath = files.next();
        QFile file(filePath);
        QVERIFY2(file.open(QIODevice::ReadOnly),
                 qPrintable(filePath));
        const QByteArray contents = file.readAll();
        const QList<QByteArray> terminatingCalls = {
            "Q_ASSERT",
            "qFatal(",
            "Q_UNREACHABLE",
            "Q_CHECK_PTR",
            "std::abort(",
            "std::terminate("
        };
        for (const QByteArray& call : terminatingCalls) {
            QVERIFY2(
                !contents.contains(call),
                qPrintable(QStringLiteral(
                    "Process-terminating call %1 found in %2")
                               .arg(
                                   QString::fromLatin1(call),
                                   filePath)));
        }
    }
}

int runArchitectureTests(int argc, char** argv)
{
    ArchitectureTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "tst_architecture.moc"
