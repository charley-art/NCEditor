#include "commands/EditCommand.h"
#include "commands/UndoManager.h"
#include "clipboard/EditorClipboard.h"
#include "cursor/EditorCursor.h"
#include "decorations/TextDecorationStore.h"
#include "document/DocumentModel.h"
#include "document/PersistentRope.h"
#include "editing/EditorLimits.h"
#include "editing/EditorError.h"
#include "io/DocumentIO.h"
#include "io/DocumentTransfer.h"
#include "parsing/ParserService.h"
#include "presentation/EditorLineWindowModel.h"
#include "search/CurrentFindSession.h"
#include "session/EditorSession.h"
#include "tasks/WorkspaceTaskManager.h"
#include "workspace/EditorWorkspace.h"

#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QFontMetricsF>
#include <QFontDatabase>
#include <QFontInfo>
#include <QImage>
#include <QInputMethodEvent>
#include <QInputMethodQueryEvent>
#include <QKeyEvent>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QTextCodec>
#include <QtTest>

#include <memory>
#include <thread>

namespace {

LoadedDocument makeDocument(const QString& text)
{
    LoadedDocument document;
    document.filePath = QStringLiteral("unit-test.nc");
    if (!text.isEmpty()) {
        document.chunks.append(text);
    }
    document.encoding = QStringLiteral("UTF-8");
    document.lineEnding = QStringLiteral("\n");
    return document;
}

std::unique_ptr<CurrentFindSession> makeFindSession(
    EditorSession& session,
    WorkspaceTaskManager* taskManager = nullptr)
{
    std::unique_ptr<CurrentFindSession> find(
        new CurrentFindSession(taskManager));
    if (!find->bindTarget(
            session.findTargetForTests())) {
        return std::unique_ptr<CurrentFindSession>();
    }
    return find;
}

class TestEditorSession : public EditorSession {
public:
    explicit TestEditorSession(
        WorkspaceTaskManager* taskManager = nullptr,
        QObject* parent = nullptr,
        EditorClipboard* clipboard = nullptr)
        : EditorSession(parent, clipboard)
        , m_find(taskManager)
    {
        m_find.bindTarget(findTargetForTests());
    }

    CurrentFindSession* searchState()
    {
        return &m_find;
    }

    bool isLoading() const
    {
        return m_find.isLoading();
    }

    int searchResultCount() const
    {
        return m_find.searchResultCount();
    }

    QString searchSummary() const
    {
        return m_find.searchSummary();
    }

    void findText(const QString& query)
    {
        m_find.findText(query);
    }

    void endSearch()
    {
        m_find.end();
    }

    void findNext()
    {
        m_find.findNext();
    }

    void findPrevious()
    {
        m_find.findPrevious();
    }

    void replaceCurrent(
        const QString& query,
        const QString& replacement)
    {
        m_find.replaceCurrent(query, replacement);
    }

    void replaceAll(
        const QString& query,
        const QString& replacement)
    {
        m_find.replaceAll(query, replacement);
    }

private:
    CurrentFindSession m_find;
};

EditResult applyDocumentEdit(DocumentModel& document,
                             int offset,
                             int removedLength,
                             const QString& insertedText)
{
    SelectionRange before;
    before.anchor = offset;
    before.head = offset;
    SelectionRange after;
    after.anchor = offset + insertedText.length();
    after.head = after.anchor;
    EditCommand command = EditCommand::replace(document,
                                                offset,
                                                removedLength,
                                                insertedText,
                                                before,
                                                after);
    if (command.isEmpty()) {
        EditResult result;
        result.applied = true;
        return result;
    }
    return document.execute(std::move(command));
}

bool writeUtf8File(const QString& filePath, const QByteArray& bytes)
{
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    return file.write(bytes) == bytes.size();
}

bool writeRepeatedUtf8Rows(const QString& filePath, const QByteArray& row, int rowCount)
{
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    for (int i = 0; i < rowCount; ++i) {
        if (file.write(row) != row.size()) {
            return false;
        }
    }
    return true;
}

bool filesEqual(const QString& leftPath, const QString& rightPath)
{
    QFile left(leftPath);
    QFile right(rightPath);
    if (!left.open(QIODevice::ReadOnly) || !right.open(QIODevice::ReadOnly)) {
        return false;
    }
    if (left.size() != right.size()) {
        return false;
    }

    const int bufferSize = 1024 * 1024;
    while (!left.atEnd()) {
        const QByteArray leftBytes = left.read(bufferSize);
        const QByteArray rightBytes = right.read(bufferSize);
        if (leftBytes != rightBytes) {
            return false;
        }
    }
    return true;
}

int expectedLineCount(const QString& text)
{
    return text.count(QLatin1Char('\n')) + 1;
}

QString snapshotText(const TextSnapshot& snapshot)
{
    return snapshot.content.text(0, snapshot.content.length());
}

int snapshotChunkCount(const TextSnapshot& snapshot)
{
    int count = 0;
    snapshot.content.forEachChunk(
        [&count](int, const QString&) { ++count; });
    return count;
}

int snapshotMaximumChunkLength(const TextSnapshot& snapshot)
{
    int maximum = 0;
    snapshot.content.forEachChunk(
        [&maximum](int, const QString& text) {
            maximum = std::max(maximum, text.length());
        });
    return maximum;
}

LoadedDocument makeLargeChunkedDocument()
{
    const int rowLength = 80;
    const int rowsPerChunk = 13108;
    const int chunkCount = 40;

    QString row(rowLength - 1, QLatin1Char('G'));
    row.append(QLatin1Char('\n'));

    QString chunkText;
    chunkText.reserve(rowLength * rowsPerChunk);
    for (int rowIndex = 0; rowIndex < rowsPerChunk; ++rowIndex) {
        chunkText.append(row);
    }

    LoadedDocument document;
    document.filePath = QStringLiteral("large-unit-test.nc");
    document.encoding = QStringLiteral("UTF-8");
    document.lineEnding = QStringLiteral("\n");
    document.chunks.reserve(chunkCount);

    for (int chunkIndex = 0; chunkIndex < chunkCount; ++chunkIndex) {
        QString uniqueChunkText = chunkText;
        uniqueChunkText[0] = QLatin1Char('A' + (chunkIndex % 26));
        document.chunks.append(std::move(uniqueChunkText));
    }

    return document;
}

LoadedDocument makeTenMiBHundredThousandLineDocument()
{
    constexpr int RowCount = 100000;
    constexpr int RowsPerChunk = 10000;
    QString row = QStringLiteral("N123456 G01 X123.456 Y654.321 Z12.345 F1200 ");
    row += QString(55, QLatin1Char('A'));
    row += QLatin1Char('\n');

    QString chunkText;
    chunkText.reserve(row.length() * RowsPerChunk);
    for (int i = 0; i < RowsPerChunk; ++i) {
        chunkText += row;
    }

    LoadedDocument document;
    document.filePath = QStringLiteral("ten-mib-100k-lines.nc");
    document.encoding = QStringLiteral("UTF-8");
    document.lineEnding = QStringLiteral("\n");
    document.chunks.reserve(RowCount / RowsPerChunk);
    for (int i = 0; i < RowCount / RowsPerChunk; ++i) {
        document.chunks.append(chunkText);
    }
    return document;
}

LoadedDocument makeSizedLineDocument(int totalLength)
{
    const int rowLength = 1024;
    const int rowsPerChunk = 1024;
    QString row(rowLength - 1, QLatin1Char('A'));
    row.append(QLatin1Char('\n'));
    QString fullChunk;
    fullChunk.reserve(rowLength * rowsPerChunk);
    for (int rowIndex = 0;
         rowIndex < rowsPerChunk;
         ++rowIndex) {
        fullChunk += row;
    }

    LoadedDocument document;
    document.filePath =
        QStringLiteral("sized-line-document.nc");
    while (totalLength >= fullChunk.length()) {
        document.chunks.append(fullChunk);
        totalLength -= fullChunk.length();
    }
    if (totalLength > 0) {
        QString tail;
        tail.reserve(totalLength);
        while (totalLength >= row.length()) {
            tail += row;
            totalLength -= row.length();
        }
        if (totalLength > 0) {
            tail += QString(
                totalLength,
                QLatin1Char('A'));
        }
        document.chunks.append(std::move(tail));
    }
    return document;
}

QString makeBoundedLinesText(int totalLength)
{
    LoadedDocument document =
        makeSizedLineDocument(totalLength);
    QString text;
    text.reserve(totalLength);
    for (const QString& chunk : document.chunks) {
        text += chunk;
    }
    return text;
}

LoadedDocument makeChunkedDocument(const QVector<QString>& chunkTexts)
{
    LoadedDocument document;
    document.filePath = QStringLiteral("chunked-unit-test.nc");
    document.encoding = QStringLiteral("UTF-8");
    document.lineEnding = QStringLiteral("\n");
    document.chunks.reserve(chunkTexts.size());

    for (const QString& chunkText : chunkTexts) {
        document.chunks.append(chunkText);
    }
    return document;
}

int loadedDocumentLineCount(const LoadedDocument& document)
{
    int count = 1;
    for (const QString& chunk : document.chunks) {
        count += chunk.count(QLatin1Char('\n'));
    }
    return count;
}

void verifyElapsedBelow(const char* label, qint64 elapsedMs, qint64 thresholdMs)
{
    QVERIFY2(elapsedMs < thresholdMs,
             qPrintable(QStringLiteral("%1 took %2 ms, threshold %3 ms")
                            .arg(QString::fromLatin1(label))
                            .arg(elapsedMs)
                            .arg(thresholdMs)));
}

}

class EditorCoreTests : public QObject {
    Q_OBJECT

private slots:
    void persistentRopeSupportsEditingAndLineMapping();
    void persistentRopeSnapshotRemainsImmutable();
    void persistentRopeRandomEditsMatchQString();
    void persistentRopeMaintainsTreeInvariants();
    void largeChunkedRopeFitsDeterministicLimits();
    void editorCursorOwnsMovementSelectionAndPreferredColumn();
    void editorCursorClampsExternalPositionsToDocument();
    void floatingActionMenuFitsShrinkingPane();
    void recentFileComboBoxModelsAndBounds();
    void qmlLineViewUsesBoundedModelAndPersistentEditor();
    void qmlLineViewSupportsBoundedFontScaling();
    void workspaceViewKeepsPaneFontScalingIndependent();
    void normalizedScrollBarMapsBottomToFullRange();
    void findDialogQueuesActionsUntilSearchCompletes();
    void findDialogRetainsFocusAcrossSearchTask();
    void selectedTextInputUsesUnifiedEditPipeline();
    void selectionModeKeepsNativeInputAlive();
    void editorStyleUsesConfiguredFontAndLineIndicator();
    void scrollSummaryTracksCursorLineIndependentlyOfViewport();
    void lineWindowPreservesViewportAnchorAcrossLineHeightChange();
    void nonAsciiTextUsesNativeTextEditCoordinates();
    void lineWindowMapsAsciiChineseAndCursor();
    void lineWindowRefreshesEditedLine();
    void lineWindowRemainsBoundedAcrossLongScroll();
    void lineWindowModelBoundsRowsAndMapsVirtualScroll();
    void lineWindowModelProjectsSelectionAndSearchDecoration();
    void lineWindowModelPreservesNonAsciiText();
    void lineWindowModelReturnsDetachedDisplayData();
    void qmlPresentationObjectsStayOnGuiThread();
    void documentModelRandomEditsMatchPlainTextModel();
    void workspaceTaskManagerRejectsConcurrentWork();
    void workspaceTaskManagerRetainsCanceledTaskUntilWorkerFinishes();
    void editorErrorUtilMapsStableMessages();
    void consecutiveTypingUsesBoundedRopeLeaves();
    void sessionUndoRedoPropertiesTrackHistoryBranches();
    void disabledSessionCanClearSelection();
    void documentLengthLimitAcceptsExactBoundary();
    void documentGrowthLimitRejectsAllGrowthPaths();
    void documentGrowthLimitAllowsNonGrowingEditsAndHistory();
    void workspaceForwardsDocumentGrowthLimitError();
    void dirtyStateTracksUndoRedoAndSavedHistoryNode();
    void standardClipboardShortcutsAreIgnored();
    void internalClipboardRejectsOversizedTextWithoutReplacingContent();
    void internalClipboardSurvivesSourceSessionDestruction();
    void internalClipboardCrossSessionCopyPasteAndUndo();
    void internalClipboardCutPasteAndUndoRestoreSelection();
    void emptyInternalClipboardPasteHasNoEffect();
    void nativeTextEditHandlesInputMethodCompositionAndReplacement();
    void nativeTextEditInputContextStaysBoundedOnLargeDocument();
    void snapshotStaysStableAfterCoalescedAppend();
    void growingRopeSplitsAtLeafLimit();
    void textSliceStaysStableAfterCoalescedAppend();
    void textSliceCachesRelativeLineStartsForUndo();
    void undoHistoryRetainsAtMostConfiguredCommandCount();
    void fragmented100MiBDocumentConsecutiveTypingAndUndoStayBounded();
    void fragmented100MiBDocumentConsecutiveDeletesCoalesceAndUndo();
    void fragmented100MiBDocumentRandomEditsStayInteractive();
    void sustainedRandomEditsInHighlyFragmented100MiBDocumentStayBounded();
    void largeChunkedDocumentCoreOperationsStayBounded();
    void largeChunkedDocumentFrontNewlinesUndoRedoStayBounded();
    void largeChunkedDocumentDeleteAllUndoRedoStayBounded();
    void oversizedMultiLineDeleteAllLeavesDocumentUnchanged();
    void largeChunkedDocumentSelectionExtractionStaysBounded();
    void largeDocumentLineWindowStaysBounded();
    void tenMiBHundredThousandLineEditingAndScrollStayResponsive();
    void largeDocumentWindowNavigationStaysBounded();
    void largeDocumentKeyboardNavigationStaysBounded();
    void repeatedEdgeSelectionContinuesScrollingAndExtendingSelection();
    void threadedQuickWindowSelectionStressStaysOnOwnedThreads();
    void edgeSelectionStopsAtConfiguredLimit();
    void largeDocumentVirtualScrollPositionStaysBounded();
    void maximumLineSelectionUsesBoundedPresentation();
    void nativeTextEditOwnsSearchGeometry();
    void qmlSemanticHighlightsUseFullLineGeometry();
    void oversizedSingleLineIsRejectedBeforePresentation();
    void maximumLineHorizontalScrollStaysBounded();
    void horizontalScrollClampsWhenLongLineLeavesViewport();
    void parserProducesNcTextDecorations();
    void lineWindowRefreshDoesNotPopulateSyntaxDecorations();
    void sessionKeepsSyntaxHighlightsDisabledWhileScrolling();
    void editingKeepsSyntaxHighlightsDisabled();
    void decorationSourcesRemainIndependent();
    void staleDecorationRevisionIsRejected();
    void documentIONormalizesAndRestoresCrLfFile();
    void documentIORejectsRawFileAboveLimit();
    void documentIORejectsLineAboveConfiguredLimit();
    void documentRejectsInitialLineAboveLimitAcrossChunks();
    void documentRejectsEditThatCreatesLongLineAtomically();
    void sessionRejectsEditAboveMaximumLineCount();
    void documentIOSavesUtf8SurrogatePairsAcrossEncodingBoundaries();
    void documentIODetectsAndPreservesCommonEncodings();
    void documentIOLoadsEditsAndSaves100MiBLfFileInChunks();
    void documentIOLoadChunksRemainBoundedAcrossUtf8AndCrlf();
    void documentIOCancels100MiBAsyncLoadWithProgress();
    void documentIOCancels100MiBAsyncSaveWithoutReplacingTarget();
    void markSavedIgnoresStaleAndFutureRevisions();
    void multiReplaceUndoRestoresDifferentLengthText();
    void multiReplaceUndoRestoresDeletedText();
    void batchReplaceKeepsRopeLineMetadataCorrect();
    void batchReplace1000MatchesIn100MiBStaysBoundedAndUndoable();
    void batchReplace1000MultilineMatchesIn100MiBStaysBoundedAndUndoable();
    void searchFindsMatchAcrossInternalScanWindowBoundary();
    void asyncSearchAppliesOnlyLatestQueryResult();
    void rapid100MiBSearchesCancelStaleWorkAndApplyLatestResult();
    void oversizedSearchQueryIsRejectedBeforeStarting100MiBTask();
    void maximumLengthSearchQueryMatchesAcrossStorageBoundary();
    void longSearchQueryAcrossThousandsOf100MiBFragmentsStaysBounded();
    void repeatedSearchesReuseSnapshotWithoutStaleResults();
    void searchResultsInvalidateAndRefreshAfterDocumentEdit();
    void rapid100MiBEditsDebounceSearchRefreshIntoOneTask();
    void closingSearchStops100MiBRefreshAfterLaterEdits();
    void closingSearchCancelsRunning100MiBTask();
    void currentFindTargetDestructionCancelsRunningTask();
    void currentFindTargetRebindIgnoresOldDocumentChanges();
    void searchStopsAtStoredMatchLimitAndDisablesReplaceAll();
    void searchCentersBoundedWindowAroundCursorAndReportsGlobalOrdinal();
    void limitedSearchFindNextAndReplaceContinuePastStoredMatches();
    void limitedSearchCanPageBackwardAcrossMultipleBatches();
    void singleReplaceUpdatesComplete100MiBResultsWithoutRescan();
    void singleReplaceFallsBackWhenBoundaryCreatesMatch();
    void replaceAllStillWorksAtLimit();
    void workspaceLoadingTracksOpenAndSave();
    void workspaceLoadingTracks100MiBOpenAndSave();
    void workspaceCreatesUntitledDocumentAndSavesAsQStringPath();
    void workspaceNewReplacesActiveSessionAfterDirtyDecision();
    void workspaceOpenReplacesActiveSessionTransactionally();
    void workspaceOpenAdditionalAppendsUpToLimit();
    void workspaceDirtyCloseRequiresExplicitDecision();
    void workspaceSaveAndCloseHonorsSavedRevision();
    void workspaceRecentFilesStayBoundedAndSaveAsAdds();
    void workspaceSwitchFileHandlesUntitledAndExistingWindow();
};

void EditorCoreTests::persistentRopeSupportsEditingAndLineMapping()
{
    PersistentRope rope =
        PersistentRope::fromText(QStringLiteral("A\nBC\n\nD"));

    QCOMPARE(rope.length(), 7);
    QCOMPARE(rope.lineCount(), 4);
    QCOMPARE(rope.lineStartOffset(0), 0);
    QCOMPARE(rope.lineStartOffset(1), 2);
    QCOMPARE(rope.lineStartOffset(2), 5);
    QCOMPARE(rope.lineStartOffset(3), 6);
    QCOMPARE(rope.lineEndOffset(0), 1);
    QCOMPARE(rope.lineEndOffset(1), 4);
    QCOMPARE(rope.lineEndOffset(2), 5);
    QCOMPARE(rope.lineEndOffset(3), 7);
    QCOMPARE(rope.lineLength(2), 0);
    QCOMPARE(rope.lineFromOffset(5), 2);
    QCOMPARE(rope.columnFromOffset(4), 2);
    QCOMPARE(rope.offsetFromLineColumn(1, 20), 4);

    rope = rope.replaced(2, 2, QStringLiteral("X\nYZ"));
    QCOMPARE(rope.allText(), QStringLiteral("A\nX\nYZ\n\nD"));
    QCOMPARE(rope.lineCount(), 5);

    QCOMPARE(rope.text(2, 5), QStringLiteral("X\nYZ\n"));
    QVERIFY(rope.invariantsHoldForTests());
}

void EditorCoreTests::persistentRopeSnapshotRemainsImmutable()
{
    QString source;
    source.reserve(20000);
    for (int i = 0; i < 2000; ++i) {
        source += QStringLiteral("N10 G01 X1\n");
    }

    PersistentRope rope = PersistentRope::fromText(source);
    const PersistentRope::Snapshot before = rope.snapshot();

    rope = rope.replaced(0, 3, QStringLiteral("M30"));
    rope = rope.replaced(rope.length(), 0, QStringLiteral("END\n"));

    QCOMPARE(before.text(0, before.length()), source);
    QCOMPARE(before.lineCount(), source.count(QLatin1Char('\n')) + 1);
    QVERIFY(rope.allText() != source);
    QVERIFY(rope.invariantsHoldForTests());
}

void EditorCoreTests::persistentRopeRandomEditsMatchQString()
{
    QRandomGenerator random(0x51A7E123U);
    QString expected = QStringLiteral("N10 G54\nN20 G01 X0\nM30\n");
    PersistentRope rope = PersistentRope::fromText(expected);

    for (int operation = 0; operation < 20000; ++operation) {
        const int offset = expected.isEmpty()
            ? 0
            : static_cast<int>(random.bounded(
                  static_cast<quint32>(expected.length() + 1)));
        const int maximumRemoval =
            std::min(12, expected.length() - offset);
        const int removedLength = maximumRemoval > 0
            ? static_cast<int>(random.bounded(
                  static_cast<quint32>(maximumRemoval + 1)))
            : 0;
        const int insertedLength =
            static_cast<int>(random.bounded(13U));
        QString inserted;
        inserted.reserve(insertedLength);
        for (int i = 0; i < insertedLength; ++i) {
            const quint32 choice = random.bounded(12U);
            inserted += choice == 0
                ? QLatin1Char('\n')
                : QLatin1Char('A' + static_cast<char>(choice - 1));
        }

        expected.replace(offset, removedLength, inserted);
        rope = rope.replaced(offset, removedLength, inserted);

        if (operation % 50 != 0) {
            continue;
        }
        QCOMPARE(rope.allText(), expected);
        QCOMPARE(rope.length(), expected.length());
        QCOMPARE(rope.lineCount(),
                 expected.count(QLatin1Char('\n')) + 1);
        QVERIFY(rope.invariantsHoldForTests());

        const int probe = expected.isEmpty()
            ? 0
            : static_cast<int>(random.bounded(
                  static_cast<quint32>(expected.length() + 1)));
        const int expectedLine =
            expected.left(probe).count(QLatin1Char('\n'));
        const int previousBreak =
            probe > 0
                ? expected.lastIndexOf(QLatin1Char('\n'), probe - 1)
                : -1;
        QCOMPARE(rope.lineFromOffset(probe), expectedLine);
        QCOMPARE(rope.columnFromOffset(probe),
                 probe - previousBreak - 1);
    }

    QCOMPARE(rope.allText(), expected);
    QVERIFY(rope.invariantsHoldForTests());
}

void EditorCoreTests::persistentRopeMaintainsTreeInvariants()
{
    QString text;
    text.reserve(2 * 1024 * 1024);
    for (int i = 0; i < 160000; ++i) {
        text += QStringLiteral("G01 X1 Y2\n");
    }

    PersistentRope rope = PersistentRope::fromText(text);
    QVERIFY(rope.nodeCount() > 1);
    QVERIFY(rope.depthForTests() < 128);
    QVERIFY(rope.invariantsHoldForTests());

    for (int i = 0; i < 5000; ++i) {
        const int offset = (i * 7919) % (rope.length() + 1);
        rope = rope.replaced(offset, 0, QStringLiteral("X"));
    }
    QVERIFY(rope.depthForTests() < 192);
    QVERIFY(rope.invariantsHoldForTests());
}

void EditorCoreTests::largeChunkedRopeFitsDeterministicLimits()
{
    LoadedDocument loaded = makeLargeChunkedDocument();
    const PersistentRope rope =
        PersistentRope::fromChunks(std::move(loaded.chunks));
    QCOMPARE(rope.length(), 41945600);
    QVERIFY(rope.length() <= EditorLimits::MaximumDocumentQChars);
    QVERIFY(rope.nodeCount() <= EditorLimits::MaximumRopeNodeCount);
    QVERIFY(rope.invariantsHoldForTests());
}

void EditorCoreTests::editorCursorOwnsMovementSelectionAndPreferredColumn()
{
    DocumentModel document;
    document.initialize(makeDocument(QStringLiteral("abc\nx\n12345")));
    EditorCursor cursor(document);

    cursor.setPosition(3);
    QCOMPARE(cursor.position(), 3);
    QCOMPARE(cursor.preferredColumn(), -1);

    cursor.moveDown();
    QCOMPARE(document.lineFromOffset(cursor.position()), 1);
    QCOMPARE(document.columnFromOffset(cursor.position()), 1);
    QCOMPARE(cursor.preferredColumn(), 3);

    cursor.moveDown();
    QCOMPARE(document.lineFromOffset(cursor.position()), 2);
    QCOMPARE(document.columnFromOffset(cursor.position()), 3);
    QCOMPARE(cursor.preferredColumn(), 3);

    cursor.moveLeft();
    QCOMPARE(cursor.preferredColumn(), -1);

    cursor.selectRange(1, 3);
    QVERIFY(cursor.hasSelection());
    cursor.moveLeft();
    QCOMPARE(cursor.position(), 1);
    QVERIFY(!cursor.hasSelection());

    cursor.selectRange(1, 3);
    cursor.moveRight();
    QCOMPARE(cursor.position(), 3);
    QVERIFY(!cursor.hasSelection());

    cursor.setPosition(1);
    cursor.moveRight(SelectionMode::Extend);
    QCOMPARE(cursor.selection().anchor, 1);
    QCOMPARE(cursor.selection().head, 2);
    cursor.moveToDocumentEnd(SelectionMode::Extend);
    QCOMPARE(cursor.selection().anchor, 1);
    QCOMPARE(cursor.selection().head, document.length());
    cursor.clearSelection();
    QVERIFY(!cursor.hasSelection());
    QCOMPARE(cursor.position(), document.length());
}

void EditorCoreTests::editorCursorClampsExternalPositionsToDocument()
{
    DocumentModel document;
    document.initialize(makeDocument(QStringLiteral("G1 X10")));
    EditorCursor cursor(document);

    cursor.setPosition(-100);
    QCOMPARE(cursor.position(), 0);
    cursor.setPosition(document.length() + 100);
    QCOMPARE(cursor.position(), document.length());

    SelectionRange range;
    range.anchor = -10;
    range.head = document.length() + 10;
    cursor.setSelection(range);
    QCOMPARE(cursor.selection().anchor, 0);
    QCOMPARE(cursor.selection().head, document.length());
}

void EditorCoreTests::floatingActionMenuFitsShrinkingPane()
{
    const QString qmlPath =
        QFINDTESTDATA("../qml/FloatingActionMenu.qml");
    QVERIFY2(QFile::exists(qmlPath), qPrintable(qmlPath));

    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(qmlPath));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));

    auto* menu = qobject_cast<QQuickItem*>(object.get());
    QVERIFY(menu);

    QQuickItem boundary;
    boundary.setWidth(220.0);
    boundary.setHeight(140.0);
    menu->setParentItem(&boundary);
    QVERIFY(menu->setProperty("boundaryItem", QVariant::fromValue(&boundary)));

    QVariantList actions;
    for (int index = 0; index < 9; ++index) {
        auto* action = new QQmlPropertyMap(menu);
        action->insert(QStringLiteral("text"), QStringLiteral("Action %1").arg(index));
        action->insert(QStringLiteral("iconKey"), QStringLiteral("copy"));
        action->insert(QStringLiteral("enabled"), true);
        action->insert(QStringLiteral("checkable"), false);
        action->insert(QStringLiteral("checked"), false);
        actions.append(QVariant::fromValue(action));
    }
    QVERIFY(menu->setProperty("actions", actions));
    QCoreApplication::processEvents();

    QVERIFY(menu->clip());
    QVERIFY(menu->width() <= boundary.width());
    QVERIFY(menu->height() <= boundary.height());
    QVERIFY(menu->property("contentWidth").toReal() <= menu->width());

    boundary.setWidth(70.0);
    boundary.setHeight(36.0);
    QCoreApplication::processEvents();

    QVERIFY(menu->width() <= boundary.width());
    QVERIFY(menu->height() <= boundary.height());
    QVERIFY(menu->property("contentWidth").toReal() <= menu->width());
}

void EditorCoreTests::recentFileComboBoxModelsAndBounds()
{
    const QString qmlPath =
        QFINDTESTDATA("../qml/RecentFileComboBox.qml");
    QVERIFY2(QFile::exists(qmlPath), qPrintable(qmlPath));

    QQmlEngine engine;
    QStringList qmlWarnings;
    connect(
        &engine,
        &QQmlEngine::warnings,
        this,
        [&](const QList<QQmlError>& warnings) {
            for (const QQmlError& warning : warnings) {
                qmlWarnings.append(warning.toString());
            }
        });
    QQmlComponent component(
        &engine, QUrl::fromLocalFile(qmlPath));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));

    auto* combo = qobject_cast<QQuickItem*>(object.get());
    QVERIFY(combo);

    QQuickWindow window;
    window.setGeometry(0, 0, 340, 150);
    window.setOpacity(0.01);
    QQuickItem boundary(window.contentItem());
    boundary.setX(10.0);
    boundary.setY(5.0);
    boundary.setWidth(300.0);
    boundary.setHeight(110.0);
    combo->setParentItem(&boundary);
    combo->setWidth(300.0);
    combo->setHeight(40.0);
    QVERIFY(combo->setProperty(
        "boundaryItem",
        QVariant::fromValue(&boundary)));

    const QStringList paths = {
        QStringLiteral("C:/NC/recent-1.nc"),
        QStringLiteral("C:/NC/recent-2.nc"),
        QStringLiteral("C:/NC/recent-3.nc"),
        QStringLiteral("C:/NC/recent-4.nc"),
        QStringLiteral("C:/NC/recent-5.nc")
    };
    QVERIFY(combo->setProperty(
        "recentFilePaths", paths));
    QCoreApplication::processEvents();
    QCOMPARE(
        combo->property("defaultBackgroundColor").value<QColor>(),
        QColor(QStringLiteral("#171E2E")));
    QCOMPARE(
        combo->property("focusBackgroundColor").value<QColor>(),
        QColor(QStringLiteral("#2E3A54")));
    QCOMPARE(
        combo->property("activeBorderColor").value<QColor>(),
        QColor(QStringLiteral("#43C997")));
    QCOMPARE(
        combo->property("currentItemColor").value<QColor>(),
        QColor(QStringLiteral("#18855E")));
    QCOMPARE(
        combo->property("textColor").value<QColor>(),
        QColor(QStringLiteral("#FFFFFF")));
    QCOMPARE(combo->property("count").toInt(), 6);
    QCOMPARE(combo->property("currentIndex").toInt(), 0);
    QCOMPARE(
        combo->property("displayText").toString(),
        QString::fromUtf8(
            "\xE6\x96\xB0\xE6\x96\x87\xE4\xBB\xB6"));

    QVERIFY(combo->setProperty(
        "currentFilePath", paths.at(1)));
    QVERIFY(combo->setProperty("dirty", true));
    QCoreApplication::processEvents();
    QCOMPARE(combo->property("count").toInt(), 5);
    QCOMPARE(combo->property("currentIndex").toInt(), 1);
    QCOMPARE(
        combo->property("displayText").toString(),
        QStringLiteral("* ") + paths.at(1));

    QSignalSpy selectedSpy(
        object.get(),
        SIGNAL(fileSelected(QString)));
    QVERIFY(object->setProperty("currentIndex", 2));
    QVERIFY(QMetaObject::invokeMethod(
        object.get(),
        "activated",
        Q_ARG(int, 2)));
    QCOMPARE(selectedSpy.count(), 1);
    QCOMPARE(
        selectedSpy.at(0).at(0).toString(),
        paths.at(2));

    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.isExposed(), 5000);
    QObject* popup =
        combo->property("popup").value<QObject*>();
    QVERIFY(popup);
    QVERIFY(QMetaObject::invokeMethod(popup, "open"));
    QTRY_VERIFY_WITH_TIMEOUT(
        popup->property("visible").toBool(),
        1000);
    QVERIFY(popup->property("x").toReal() >= 0.0);
    QVERIFY(popup->property("y").toReal() >= combo->height());
    QVERIFY(
        popup->property("x").toReal()
            + popup->property("width").toReal()
        <= boundary.width());
    QVERIFY(
        popup->property("y").toReal()
            + popup->property("height").toReal()
        <= boundary.height());

    boundary.setHeight(70.0);
    QCoreApplication::processEvents();
    QVERIFY(
        popup->property("y").toReal()
            + popup->property("height").toReal()
        <= boundary.height());

    QVERIFY(combo->setProperty(
        "workspaceEnabled", false));
    QTRY_VERIFY_WITH_TIMEOUT(
        !popup->property("visible").toBool(),
        1000);
    window.hide();
    QVERIFY2(
        qmlWarnings.isEmpty(),
        qPrintable(qmlWarnings.join(QLatin1Char('\n'))));
}

void EditorCoreTests::qmlLineViewUsesBoundedModelAndPersistentEditor()
{
    const QString qmlPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    QVERIFY2(QFile::exists(qmlPath), qPrintable(qmlPath));

    QString text;
    for (int line = 0; line < 1000; ++line) {
        text += QStringLiteral("N%1 G54\n").arg(line);
    }
    EditorSession session;
    QVERIFY(session.initialize(makeDocument(text)));

    QQmlEngine engine;
    QStringList qmlWarnings;
    connect(
        &engine,
        &QQmlEngine::warnings,
        this,
        [&](const QList<QQmlError>& warnings) {
            for (const QQmlError& warning : warnings) {
                qmlWarnings.append(warning.toString());
            }
        });
    QQmlComponent component(
        &engine, QUrl::fromLocalFile(qmlPath));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));

    QQuickItem* view =
        qobject_cast<QQuickItem*>(object.get());
    QVERIFY(view);
    QQuickWindow window;
    window.setGeometry(0, 0, 640, 300);
    window.setOpacity(0.01);
    view->setParentItem(window.contentItem());
    view->setSize(QSizeF(640.0, 300.0));
    QVERIFY(view->setProperty(
        "session",
        QVariant::fromValue(
            static_cast<QObject*>(&session))));
    QVERIFY(view->setProperty("editorActive", true));

    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.isExposed(), 5000);
    QCoreApplication::processEvents();
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    QVERIFY(model->rowCount()
            <= model->visibleLineCount() * 3 + 2);

    QObject* editor =
        view->findChild<QObject*>(
            QStringLiteral("activeEditor"));
    QVERIFY(editor);
    QCOMPARE(
        view->findChildren<QObject*>(
            QStringLiteral("activeEditor")).size(),
        1);
    QCOMPARE(
        editor->property("text").toString(),
        model->activeLineText());

    const QString edited =
        model->activeLineText()
        + QString::fromUtf8("\xE4\xBD\xA0\xE5\xA5\xBD");
    QVERIFY(editor->setProperty("text", edited));
    QTRY_COMPARE_WITH_TIMEOUT(
        session.document()->lineText(0),
        edited,
        1000);

    QVERIFY(editor->setProperty(
        "cursorPosition", edited.length()));
    QInputMethodEvent inputMethodEvent;
    inputMethodEvent.setCommitString(
        QString::fromUtf8(
            "\xE4\xB8\x96\xE7\x95\x8C"));
    QCoreApplication::sendEvent(
        editor, &inputMethodEvent);
    QTRY_COMPARE_WITH_TIMEOUT(
        session.document()->lineText(0),
        edited
            + QString::fromUtf8(
                "\xE4\xB8\x96\xE7\x95\x8C"),
        1000);

    model->setVerticalScrollPosition(1.0);
    QCoreApplication::processEvents();
    QVERIFY(model->windowStartLine() > 0);
    QVERIFY(model->rowCount()
            <= model->visibleLineCount() * 3 + 2);
    QCOMPARE(
        view->findChildren<QObject*>(
            QStringLiteral("activeEditor")).size(),
        1);

    const QImage rendered = window.grabWindow();
    if (!rendered.isNull()) {
        QCOMPARE(rendered.size(), QSize(640, 300));
        bool hasVisibleContent = false;
        const QColor background(
            QStringLiteral("#0F1623"));
        for (int y = 0;
             y < rendered.height()
                 && !hasVisibleContent;
             y += 4) {
            for (int x = 0;
                 x < rendered.width();
                 x += 4) {
                const QColor pixel =
                    rendered.pixelColor(x, y);
                if (pixel.alpha() > 0
                    && pixel.rgb()
                        != background.rgb()) {
                    hasVisibleContent = true;
                    break;
                }
            }
        }
        QVERIFY(hasVisibleContent);
    }
    window.hide();

    QVERIFY2(
        qmlWarnings.isEmpty(),
        qPrintable(qmlWarnings.join(QLatin1Char('\n'))));
}

void EditorCoreTests::qmlLineViewSupportsBoundedFontScaling()
{
    const QString qmlPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    QVERIFY2(QFile::exists(qmlPath), qPrintable(qmlPath));

    EditorSession session;
    QVERIFY(session.initialize(
        makeDocument(QStringLiteral("G54\nM30\n"))));

    QQmlEngine engine;
    QQmlComponent component(
        &engine, QUrl::fromLocalFile(qmlPath));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));

    QQuickItem* view =
        qobject_cast<QQuickItem*>(object.get());
    QVERIFY(view);
    QQuickWindow window;
    window.setGeometry(0, 0, 640, 300);
    window.setOpacity(0.01);
    view->setParentItem(window.contentItem());
    view->setSize(QSizeF(640.0, 300.0));
    QVERIFY(view->setProperty(
        "session",
        QVariant::fromValue(
            static_cast<QObject*>(&session))));
    QVERIFY(view->setProperty("editorActive", true));

    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.isExposed(), 5000);
    QCoreApplication::processEvents();

    QSignalSpy fontRequestSpy(
        object.get(), SIGNAL(fontSizeRequested(int)));
    QVERIFY(QMetaObject::invokeMethod(
        object.get(),
        "requestEditorFontSize",
        Q_ARG(QVariant, QVariant(100)),
        Q_ARG(QVariant, QVariant(150.0))));
    QCOMPARE(fontRequestSpy.count(), 1);
    QCOMPARE(fontRequestSpy.takeFirst().at(0).toInt(), 32);

    QVERIFY(view->setProperty("editorFontPixelSize", 32));
    QTRY_COMPARE_WITH_TIMEOUT(
        session.lineWindowModelForTests()->lineHeight(),
        44.0,
        1000);
    QObject* editor = view->findChild<QObject*>(
        QStringLiteral("activeEditor"));
    QVERIFY(editor);
    QCOMPARE(editor->property("font").value<QFont>().pixelSize(), 32);

    QVERIFY(QMetaObject::invokeMethod(
        object.get(),
        "requestEditorFontSize",
        Q_ARG(QVariant, QVariant(1)),
        Q_ARG(QVariant, QVariant(150.0))));
    QCOMPARE(fontRequestSpy.count(), 1);
    QCOMPARE(fontRequestSpy.takeFirst().at(0).toInt(), 12);
    window.hide();
}

void EditorCoreTests::workspaceViewKeepsPaneFontScalingIndependent()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString filePath =
        tempDir.filePath(QStringLiteral("second.nc"));
    QVERIFY(writeUtf8File(
        filePath, QByteArrayLiteral("G54\nM30\n")));

    EditorWorkspace workspace;
    workspace.createNewDocument();
    workspace.openAdditionalFile(filePath);
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.isLoading(), 5000);
    QCOMPARE(workspace.sessionCount(), 2);
    QCOMPARE(workspace.activeIndex(), 1);

    const QString qmlPath =
        QFINDTESTDATA("../qml/EditorWorkspaceView.qml");
    QVERIFY2(QFile::exists(qmlPath), qPrintable(qmlPath));

    QQmlEngine engine;
    engine.rootContext()->setContextProperty(
        QStringLiteral("editorWorkspace"), &workspace);
    QQmlComponent component(
        &engine, QUrl::fromLocalFile(qmlPath));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));

    QQuickItem* view =
        qobject_cast<QQuickItem*>(object.get());
    QVERIFY(view);
    QQuickWindow window;
    window.setGeometry(0, 0, 900, 500);
    window.setOpacity(0.01);
    view->setParentItem(window.contentItem());
    view->setSize(QSizeF(900.0, 500.0));
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.isExposed(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(
        object->property("activeEditorFontPixelSize").toInt(),
        18,
        1000);

    QVERIFY(QMetaObject::invokeMethod(
        object.get(), "increaseActiveEditorFontSize"));
    QTRY_COMPARE_WITH_TIMEOUT(
        object->property("activeEditorFontPixelSize").toInt(),
        20,
        1000);

    workspace.setActiveIndex(0);
    QTRY_COMPARE_WITH_TIMEOUT(
        object->property("activeEditorFontPixelSize").toInt(),
        18,
        1000);
    QVERIFY(QMetaObject::invokeMethod(
        object.get(), "decreaseActiveEditorFontSize"));
    QTRY_COMPARE_WITH_TIMEOUT(
        object->property("activeEditorFontPixelSize").toInt(),
        16,
        1000);

    workspace.setActiveIndex(1);
    QTRY_COMPARE_WITH_TIMEOUT(
        object->property("activeEditorFontPixelSize").toInt(),
        20,
        1000);
    window.hide();
}

void EditorCoreTests::normalizedScrollBarMapsBottomToFullRange()
{
    const QString qmlPath =
        QFINDTESTDATA("../qml/NormalizedScrollBar.qml");
    QVERIFY2(QFile::exists(qmlPath), qPrintable(qmlPath));

    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(qmlPath));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));

    QVERIFY(object->setProperty("size", 0.05));
    QVERIFY(object->setProperty("normalizedPosition", 1.0));
    QCoreApplication::processEvents();
    QVERIFY(qAbs(object->property("position").toReal() - 0.95) < 0.0001);

    QVariant normalized;
    QVERIFY(QMetaObject::invokeMethod(object.get(), "normalizedPositionForHandle",
                                      Q_RETURN_ARG(QVariant, normalized),
                                      Q_ARG(QVariant, QVariant(0.95))));
    QVERIFY(qAbs(normalized.toReal() - 1.0) < 0.0001);
}

void EditorCoreTests::findDialogQueuesActionsUntilSearchCompletes()
{
    const QString qmlPath =
        QFINDTESTDATA("../qml/FindReplaceDialog.qml");
    QVERIFY2(QFile::exists(qmlPath), qPrintable(qmlPath));

    WorkspaceTaskManager async;
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("s a s")));
    std::unique_ptr<CurrentFindSession> find =
        makeFindSession(session, &async);
    QVERIFY(find);

    QQmlEngine engine;
    QStringList qmlWarnings;
    connect(
        &engine,
        &QQmlEngine::warnings,
        this,
        [&](const QList<QQmlError>& warnings) {
            for (const QQmlError& warning : warnings) {
                qmlWarnings.append(warning.toString());
            }
        });
    QQmlComponent component(
        &engine, QUrl::fromLocalFile(qmlPath));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QVERIFY(object->setProperty(
        "findSession",
        QVariant::fromValue(
            static_cast<QObject*>(find.get()))));
    QCoreApplication::processEvents();
    QVERIFY2(
        qmlWarnings.isEmpty(),
        qPrintable(qmlWarnings.join(QLatin1Char('\n'))));
    QVERIFY(object->setProperty("queryText", QStringLiteral("s")));

    QVERIFY(QMetaObject::invokeMethod(
        object.get(),
        "requestCommand",
        Q_ARG(QVariant, QVariant(2))));
    QTRY_VERIFY_WITH_TIMEOUT(!find->isLoading(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(
        find->currentMatch().offset, 4, 5000);
    QCOMPARE(find->searchResultCount(), 2);

    QVERIFY(QMetaObject::invokeMethod(
        object.get(),
        "requestCommand",
        Q_ARG(QVariant, QVariant(1))));
    QCOMPARE(find->currentMatch().offset, 0);

    QVERIFY(QMetaObject::invokeMethod(
        object.get(),
        "requestCommand",
        Q_ARG(QVariant, QVariant(2))));
    QCOMPARE(find->currentMatch().offset, 4);

    QVERIFY(object->setProperty(
        "replacementText", QStringLiteral("X")));
    QVERIFY(QMetaObject::invokeMethod(
        object.get(),
        "requestCommand",
        Q_ARG(QVariant, QVariant(3))));
    QTRY_COMPARE_WITH_TIMEOUT(
        session.document()->allText(),
        QStringLiteral("s a X"),
        5000);

    QVERIFY(object->setProperty(
        "queryText", QStringLiteral("pending")));
    QVERIFY(object->setProperty(
        "replacementText", QStringLiteral("replacement")));
    QVERIFY(object->setProperty("replaceMode", true));
    QVERIFY(object->setProperty("pendingCommand", 4));
    QVERIFY(object->setProperty(
        "submittedQuery", QStringLiteral("stale")));
    QVERIFY(QMetaObject::invokeMethod(
        object.get(), "closed"));
    QCOMPARE(
        object->property("queryText").toString(),
        QString());
    QCOMPARE(
        object->property("replacementText").toString(),
        QString());
    QVERIFY(!object->property("replaceMode").toBool());
    QCOMPARE(object->property("pendingCommand").toInt(), 0);
    QCOMPARE(
        object->property("submittedQuery").toString(),
        QString());
    QVERIFY(!find->isActive());
    QCoreApplication::processEvents();
    QVERIFY2(
        qmlWarnings.isEmpty(),
        qPrintable(qmlWarnings.join(QLatin1Char('\n'))));
}

void EditorCoreTests::findDialogRetainsFocusAcrossSearchTask()
{
    WorkspaceTaskManager async;
    EditorSession session;
    QVERIFY(session.initialize(makeDocument(
        QStringLiteral("s a sa"))));
    session.setEnabled(true);
    std::unique_ptr<CurrentFindSession> find =
        makeFindSession(session, &async);
    QVERIFY(find);

    connect(
        &async,
        &WorkspaceTaskManager::busyChanged,
        &session,
        [&]() {
            session.setEnabled(!async.isBusy());
        });

    const QString qmlDirectory = QFileInfo(
        QFINDTESTDATA("../qml/EditorLineView.qml"))
        .absolutePath();
    QQmlEngine engine;
    engine.addImportPath(qmlDirectory);
    engine.rootContext()->setContextProperty(
        QStringLiteral("testSession"), &session);
    engine.rootContext()->setContextProperty(
        QStringLiteral("testFindSession"), find.get());

    QQmlComponent component(&engine);
    component.setData(
        QByteArrayLiteral(
            "import QtQuick 2.15\n"
            "import QtQuick.Controls 2.15\n"
            "import \".\"\n"
            "Item {\n"
            "  id: root\n"
            "  width: 640; height: 300\n"
            "  EditorLineView {\n"
            "    anchors.fill: parent\n"
            "    session: testSession\n"
            "    editorActive: true\n"
            "  }\n"
            "  FindReplaceDialog {\n"
            "    id: findDialog\n"
            "    objectName: \"findDialog\"\n"
            "    findSession: testFindSession\n"
            "    parent: root\n"
            "  }\n"
            "  function openFind() { findDialog.open() }\n"
            "}\n"),
        QUrl::fromLocalFile(
            qmlDirectory + QStringLiteral("/FocusTest.qml")));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QQuickItem* rootItem =
        qobject_cast<QQuickItem*>(object.get());
    QVERIFY(rootItem);

    QQuickWindow window;
    window.setGeometry(0, 0, 640, 300);
    window.setOpacity(0.01);
    rootItem->setParentItem(window.contentItem());
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.isExposed(), 5000);
    QVERIFY(QMetaObject::invokeMethod(
        object.get(), "openFind"));

    QObject* queryField = object->findChild<QObject*>(
        QStringLiteral("findQueryField"));
    QVERIFY(queryField);
    QTRY_VERIFY_WITH_TIMEOUT(
        queryField->property("activeFocus").toBool(),
        1000);

    QTest::keyClick(
        &window, Qt::Key_S, Qt::NoModifier);
    QTRY_COMPARE_WITH_TIMEOUT(
        queryField->property("text").toString(),
        QStringLiteral("s"),
        1000);
    QTRY_VERIFY_WITH_TIMEOUT(!find->isLoading(), 5000);
    QVERIFY(queryField->property("activeFocus").toBool());

    QTest::keyClick(
        &window, Qt::Key_A, Qt::NoModifier);
    QTRY_COMPARE_WITH_TIMEOUT(
        queryField->property("text").toString(),
        QStringLiteral("sa"),
        1000);
    QVERIFY(queryField->property("activeFocus").toBool());
    window.hide();
}

void EditorCoreTests::selectedTextInputUsesUnifiedEditPipeline()
{
    EditorSession session;
    QVERIFY(session.initialize(makeDocument(
        QStringLiteral("ABC\nDEF\n"))));
    session.cursor()->selectRange(1, 5);

    QVERIFY(session.submitActiveLineText(
        QStringLiteral("DEF"),
        QStringLiteral("DxEF"),
        2));
    QCOMPARE(session.document()->allText(),
             QStringLiteral("AxEF\n"));
    QVERIFY(!session.hasSelection());
    QCOMPARE(session.cursor()->position(), 2);

    session.undo();
    QCOMPARE(session.document()->allText(),
             QStringLiteral("ABC\nDEF\n"));
    QCOMPARE(session.cursor()->selectionStart(), 1);
    QCOMPARE(session.cursor()->selectionEnd(), 5);
}

void EditorCoreTests::selectionModeKeepsNativeInputAlive()
{
    EditorSession session;
    QVERIFY(session.initialize(makeDocument(
        QStringLiteral("ABC\nDEF\n"))));
    session.cursor()->selectRange(1, 5);

    const QString qmlPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    QQmlEngine engine;
    QQmlComponent component(
        &engine, QUrl::fromLocalFile(qmlPath));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QQuickItem* view =
        qobject_cast<QQuickItem*>(object.get());
    QVERIFY(view);

    QQuickWindow window;
    window.setGeometry(0, 0, 640, 180);
    window.setOpacity(0.01);
    view->setParentItem(window.contentItem());
    view->setSize(QSizeF(640.0, 180.0));
    QVERIFY(view->setProperty(
        "session",
        QVariant::fromValue(
            static_cast<QObject*>(&session))));
    QVERIFY(view->setProperty("editorActive", true));
    QVERIFY(view->setProperty("selectionMode", true));
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.isExposed(), 5000);

    QQuickItem* editor = qobject_cast<QQuickItem*>(
        view->findChild<QObject*>(
            QStringLiteral("activeEditor")));
    QVERIFY(editor);
    QTRY_VERIFY_WITH_TIMEOUT(editor->isVisible(), 1000);
    QVERIFY(!editor->property("readOnly").toBool());

    session.setEnabled(false);
    QCoreApplication::processEvents();
    QVERIFY(editor->isVisible());
    QVERIFY(editor->property("readOnly").toBool());
    session.setEnabled(true);
    QCoreApplication::processEvents();
    QVERIFY(editor->isVisible());
    QVERIFY(!editor->property("readOnly").toBool());

    editor->forceActiveFocus();
    QTRY_VERIFY_WITH_TIMEOUT(editor->hasActiveFocus(), 1000);

    QTest::keyClick(
        &window, Qt::Key_X, Qt::NoModifier);
    QTRY_COMPARE_WITH_TIMEOUT(
        session.document()->allText(),
        QStringLiteral("AxEF\n"),
        1000);
    QVERIFY(view->property("selectionMode").toBool());
    QVERIFY(editor->isVisible());

    QTest::keyClick(
        &window, Qt::Key_Y, Qt::NoModifier);
    QTRY_COMPARE_WITH_TIMEOUT(
        session.document()->allText(),
        QStringLiteral("AxyEF\n"),
        1000);

    session.cursor()->selectRange(1, 3);
    QCoreApplication::processEvents();
    QInputMethodEvent commit;
    commit.setCommitString(QStringLiteral("\u4E2D"));
    QCoreApplication::sendEvent(editor, &commit);
    QVERIFY(commit.isAccepted());
    QTRY_COMPARE_WITH_TIMEOUT(
        session.document()->allText(),
        QStringLiteral("A\u4E2DEF\n"),
        1000);

    session.undo();
    QCOMPARE(session.document()->allText(),
             QStringLiteral("AxyEF\n"));
    session.undo();
    QCOMPARE(session.document()->allText(),
             QStringLiteral("AxEF\n"));
    session.undo();
    QCOMPARE(session.document()->allText(),
             QStringLiteral("ABC\nDEF\n"));

    session.cursor()->selectRange(1, 5);
    session.insertLineBreak();
    QCOMPARE(session.document()->allText(),
             QStringLiteral("A\nEF\n"));
    session.undo();
    QCOMPARE(session.document()->allText(),
             QStringLiteral("ABC\nDEF\n"));
    QCOMPARE(session.cursor()->selectionStart(), 1);
    QCOMPARE(session.cursor()->selectionEnd(), 5);

    session.deleteBackward();
    QCOMPARE(session.document()->allText(),
             QStringLiteral("AEF\n"));
    session.undo();
    QCOMPARE(session.document()->allText(),
             QStringLiteral("ABC\nDEF\n"));
    window.hide();
}

void EditorCoreTests::editorStyleUsesConfiguredFontAndLineIndicator()
{
    EditorSession session;
    QVERIFY(session.initialize(
        makeDocument(QStringLiteral("G54\nM30\n"))));
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->setViewportMetrics(90.0, 30.0);
    QCOMPARE(model->lineHeight(), 30.0);
    session.setCursorAtLineColumn(1, 0, false);
    QCOMPARE(session.cursor()->line(), 1);

    const QString qmlPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    QFile qml(qmlPath);
    QVERIFY(qml.open(QIODevice::ReadOnly));
    const QByteArray contents = qml.readAll();
    QVERIFY(contents.contains("font.family: \"Open Sans\""));
    QVERIFY(contents.contains(
        "property int editorFontPixelSize: 18"));
    QVERIFY(contents.contains(
        "font.pixelSize: root.editorFontPixelSize"));
    QVERIFY(contents.contains(
        "editorFontPixelSize + 12"));
    QVERIFY(contents.contains("height: 24"));
    QVERIFY(contents.contains("text: \"\\u25B6\""));
    QVERIFY(contents.contains("font.pixelSize: 14"));
    QVERIFY(contents.contains("color: \"#FFFFFF\""));
    QVERIFY(contents.contains("? \"#00472E\""));
    QVERIFY(contents.contains(": \"#457ECE\""));
}

void EditorCoreTests::scrollSummaryTracksCursorLineIndependentlyOfViewport()
{
    QString text;
    for (int line = 0; line < 100; ++line) {
        if (line > 0) {
            text.append(QLatin1Char('\n'));
        }
        text.append(QStringLiteral("G01"));
    }

    EditorSession session;
    session.initialize(makeDocument(text));
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->setViewportMetrics(100.0, 30.0);
    QSignalSpy summarySpy(
        model,
        &EditorLineWindowModel::viewportChanged);

    model->setVerticalScrollPosition(0.5);
    QVERIFY(model->firstVisibleLine() > 1);
    QVERIFY(model->scrollSummary().startsWith(QStringLiteral("1/100")));

    const int cursorLine = 74;
    const int cursorOffset = session.document()->lineStartOffset(cursorLine);
    session.cursor()->selectRange(cursorOffset, cursorOffset);
    QVERIFY(model->scrollSummary().startsWith(QStringLiteral("75/100")));
    QVERIFY(summarySpy.count() > 0);

    model->setVerticalScrollPosition(1.0);
    QVERIFY(model->scrollSummary().contains(QStringLiteral("(100%)")));
}

void EditorCoreTests::lineWindowPreservesViewportAnchorAcrossLineHeightChange()
{
    QString text;
    for (int line = 0; line < 1000; ++line) {
        if (!text.isEmpty()) {
            text.append(QLatin1Char('\n'));
        }
        text.append(QStringLiteral("N%1").arg(line));
    }

    EditorSession session;
    QVERIFY(session.initialize(makeDocument(text)));
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->setViewportMetrics(300.0, 30.0);
    model->setVerticalScrollPosition(0.5);

    const qreal anchorY = 120.0;
    const qreal oldDocumentLine =
        (model->windowStartLine() * model->lineHeight()
         + model->contentY() + anchorY)
        / model->lineHeight();
    model->setViewportMetricsAround(
        300.0, 44.0, anchorY);
    const qreal newDocumentLine =
        (model->windowStartLine() * model->lineHeight()
         + model->contentY() + anchorY)
        / model->lineHeight();

    QVERIFY(qAbs(oldDocumentLine - newDocumentLine) < 0.001);
    QCOMPARE(model->lineHeight(), 44.0);
    model->setVerticalScrollPosition(1.0);
    QVERIFY(model->scrollSummary().contains(QStringLiteral("(100%)")));
}

void EditorCoreTests::nonAsciiTextUsesNativeTextEditCoordinates()
{
    const QString text =
        QStringLiteral("fa\u4F60\u597D\n\u52E4\u7684");
    EditorSession session;
    session.initialize(makeDocument(text));
    session.setCursorAtLineColumn(0, 3, false);
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    QCOMPARE(model->currentLine(), 0);
    QCOMPARE(model->currentColumn(), 3);
    QCOMPARE(model->activeLineText(),
             QStringLiteral("fa\u4F60\u597D"));

    const QString qmlPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    QFile qml(qmlPath);
    QVERIFY(qml.open(QIODevice::ReadOnly));
    const QByteArray contents = qml.readAll();
    QVERIFY(contents.contains("displayText.positionAt("));
}

void EditorCoreTests::lineWindowMapsAsciiChineseAndCursor()
{
    const QString text =
        QStringLiteral("G01 \u4F60\u597D X1\n\u52E4\u7684");
    EditorSession session;
    session.initialize(makeDocument(text));
    session.lineWindowModelForTests()
        ->setViewportMetrics(100.0, 30.0);
    session.setCursorAtLineColumn(0, 6, false);
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->refresh();
    QCOMPARE(model->rowCount(), 2);
    QCOMPARE(
        model->data(
            model->index(0),
            EditorLineWindowModel::PlainTextRole).toString(),
        QStringLiteral("G01 \u4F60\u597D X1"));
    QCOMPARE(
        model->data(
            model->index(0),
            EditorLineWindowModel::CursorColumnRole).toInt(),
        6);
    QCOMPARE(
        model->data(
            model->index(1),
            EditorLineWindowModel::PlainTextRole).toString(),
        QStringLiteral("\u52E4\u7684"));
}

void EditorCoreTests::lineWindowRefreshesEditedLine()
{
    EditorSession session;
    session.initialize(makeDocument(
        QStringLiteral("\u4F60\u597D\n\u52E4\u7684\n\u672B\u884C")));
    session.lineWindowModelForTests()
        ->setViewportMetrics(100.0, 30.0);
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->refresh();
    const QString firstBefore = model->data(
        model->index(0),
        EditorLineWindowModel::PlainTextRole).toString();
    const QString trailingBefore = model->data(
        model->index(2),
        EditorLineWindowModel::PlainTextRole).toString();

    session.cursor()->setPosition(
        session.document()->lineStartOffset(1) + 1);
    session.insertText(QStringLiteral("A"));
    model->refresh();
    QCOMPARE(
        model->data(
            model->index(0),
            EditorLineWindowModel::PlainTextRole).toString(),
        firstBefore);
    QCOMPARE(
        model->data(
            model->index(1),
            EditorLineWindowModel::PlainTextRole).toString(),
        QStringLiteral("\u52E4A\u7684"));
    QCOMPARE(
        model->data(
            model->index(2),
            EditorLineWindowModel::PlainTextRole).toString(),
        trailingBefore);
}

void EditorCoreTests::lineWindowRemainsBoundedAcrossLongScroll()
{
    QString text;
    for (int line = 0; line < 400; ++line) {
        if (line > 0) {
            text.append(QLatin1Char('\n'));
        }
        text.append(QStringLiteral("\u4F60\u597D G01"));
    }
    EditorSession session;
    session.initialize(makeDocument(text));
    session.lineWindowModelForTests()
        ->setViewportMetrics(60.0, 30.0);
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();

    for (int line = 0; line < 400; ++line) {
        model->setVerticalScrollPosition(
            static_cast<qreal>(line) / 399.0);
        model->refresh();
        QVERIFY(model->rowCount()
                <= model->visibleLineCount() * 3 + 2);
    }
}

void EditorCoreTests::lineWindowModelBoundsRowsAndMapsVirtualScroll()
{
    QString text;
    for (int line = 0; line < 1000; ++line) {
        text += QStringLiteral("N%1 G01 X1\n").arg(line);
    }
    EditorSession session;
    QVERIFY(session.initialize(makeDocument(text)));
    session.lineWindowModelForTests()
        ->setViewportMetrics(300.0, 30.0);

    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    QVERIFY(model);
    model->refresh();
    const int maximumRows =
        model->visibleLineCount() * 3 + 2;
    QVERIFY(model->rowCount() <= maximumRows);
    QCOMPARE(
        model->data(
            model->index(0),
            EditorLineWindowModel::DocumentLineRole).toInt(),
        model->windowStartLine());

    model->setVerticalScrollPosition(0.5);
    model->refresh();
    QVERIFY(model->windowStartLine() > 400);
    QVERIFY(model->windowStartLine() < 600);
    QVERIFY(model->contentY() >= 0.0);
    QVERIFY(model->rowCount() <= maximumRows);

    model->setVerticalScrollPosition(1.0);
    model->refresh();
    const int lastRow = model->rowCount() - 1;
    QCOMPARE(
        model->data(
            model->index(lastRow),
            EditorLineWindowModel::DocumentLineRole).toInt(),
        session.document()->lineCount() - 1);
}

void EditorCoreTests::lineWindowModelProjectsSelectionAndSearchDecoration()
{
    EditorSession session;
    QVERIFY(session.initialize(
        makeDocument(QStringLiteral("ABC\nDEF\n\nGHI"))));
    session.lineWindowModelForTests()
        ->setViewportMetrics(300.0, 30.0);
    session.cursor()->selectRange(1, 9);

    TextDecoration match;
    match.offset = 4;
    match.length = 2;
    match.kind = DecorationKind::SearchMatch;
    session.decorationStore()->replace(
        DecorationSource::Search,
        session.document()->revision(),
        { match });

    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->refresh();
    const QModelIndex first = model->index(0);
    QCOMPARE(
        model->data(
            first,
            EditorLineWindowModel::SelectionStartRole).toInt(),
        1);
    QCOMPARE(
        model->data(
            first,
            EditorLineWindowModel::SelectionEndRole).toInt(),
        3);
    QVERIFY(!model->roleNames().values().contains(
        QByteArrayLiteral("displayText")));
    QVERIFY(!model->roleNames().values().contains(
        QByteArrayLiteral("richTextEnabled")));
    QVERIFY(model->roleNames().values().contains(
        QByteArrayLiteral("selectionIncludesNewline")));

    const QModelIndex second = model->index(1);
    const QVariantList searchRanges = model->data(
        second,
        EditorLineWindowModel::SearchRangesRole).toList();
    QCOMPARE(searchRanges.size(), 1);
    const QVariantMap searchRange =
        searchRanges.first().toMap();
    QCOMPARE(searchRange.value(QStringLiteral("start")).toInt(), 0);
    QCOMPARE(searchRange.value(QStringLiteral("end")).toInt(), 2);

    const QModelIndex empty = model->index(2);
    QCOMPARE(model->data(
        empty,
        EditorLineWindowModel::SelectionStartRole).toInt(), 0);
    QCOMPARE(model->data(
        empty,
        EditorLineWindowModel::SelectionEndRole).toInt(), 0);
    QVERIFY(model->data(
        empty,
        EditorLineWindowModel::SelectionIncludesNewlineRole)
        .toBool());

    const QModelIndex secondLine = model->index(1);
    QVERIFY(model->data(
        secondLine,
        EditorLineWindowModel::SelectionIncludesNewlineRole)
        .toBool());
    const QModelIndex lastLine = model->index(3);
    QVERIFY(!model->data(
        lastLine,
        EditorLineWindowModel::SelectionIncludesNewlineRole)
        .toBool());
}

void EditorCoreTests::lineWindowModelPreservesNonAsciiText()
{
    EditorSession session;
    session.initialize(makeDocument(
        QStringLiteral("fa\u4F60\u597D")));
    session.lineWindowModelForTests()
        ->setViewportMetrics(80.0, 30.0);

    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->refresh();
    QCOMPARE(
        model->data(
            model->index(0),
            EditorLineWindowModel::PlainTextRole).toString(),
        QStringLiteral("fa\u4F60\u597D"));
}

void EditorCoreTests::lineWindowModelReturnsDetachedDisplayData()
{
    EditorSession session;
    session.initialize(makeDocument(
        QStringLiteral("fa\u4F60\u597D\nG54")));
    session.lineWindowModelForTests()
        ->setViewportMetrics(80.0, 30.0);

    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->refresh();
    QString detached = model->data(
        model->index(0),
        EditorLineWindowModel::PlainTextRole).toString();
    session.setCursorAtLineColumn(0, 2, false);
    session.insertText(QStringLiteral("X"));
    QCOMPARE(detached, QStringLiteral("fa\u4F60\u597D"));
    QCOMPARE(session.document()->lineText(0),
             QStringLiteral("faX\u4F60\u597D"));
}

void EditorCoreTests::qmlPresentationObjectsStayOnGuiThread()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("G54\n")));
    QCOMPARE(session.thread(), QCoreApplication::instance()->thread());
    QCOMPARE(
        session.lineWindowModelForTests()->thread(),
        session.thread());
}


void EditorCoreTests::documentModelRandomEditsMatchPlainTextModel()
{
    QString expected = QStringLiteral("G54\nG01 X1 Y2\nM30\n");
    DocumentModel document;
    document.initialize(makeDocument(expected));

    quint32 randomState = 0x85a308d3U;
    for (int edit = 0; edit < 10000; ++edit) {
        randomState = randomState * 1664525U + 1013904223U;
        const int offset = static_cast<int>(randomState
                                            % static_cast<quint32>(expected.length() + 1));
        randomState = randomState * 1664525U + 1013904223U;
        const int removedLength = std::min(static_cast<int>(randomState % 8U),
                                           expected.length() - offset);

        if ((edit % 7) == 0 && !expected.isEmpty()) {
            randomState = randomState * 1664525U + 1013904223U;
            const int sourceOffset = static_cast<int>(randomState
                % static_cast<quint32>(expected.length()));
            randomState = randomState * 1664525U + 1013904223U;
            const int sourceLength = std::min(1 + static_cast<int>(randomState % 12U),
                                              expected.length() - sourceOffset);
            const QString insertedText = expected.mid(sourceOffset, sourceLength);
            QVERIFY(applyDocumentEdit(
                document, offset, removedLength, insertedText).applied);
            expected.replace(offset, removedLength, insertedText);
        } else {
            randomState = randomState * 1664525U + 1013904223U;
            QString insertedText;
            switch (randomState % 5U) {
            case 0:
                insertedText = QStringLiteral("A\nB");
                break;
            case 1:
                insertedText = QString();
                break;
            default:
                insertedText = QString(1 + static_cast<int>(randomState % 5U),
                                       QLatin1Char('A' + (randomState % 26U)));
                break;
            }
            QVERIFY(applyDocumentEdit(
                document, offset, removedLength, insertedText).applied);
            expected.replace(offset, removedLength, insertedText);
        }

        if ((edit & 63) == 0) {
            QCOMPARE(document.length(), expected.length());
            QCOMPARE(document.allText(), expected);
            QCOMPARE(document.lineCount(), expectedLineCount(expected));
            if (!expected.isEmpty()) {
                randomState = randomState * 1664525U + 1013904223U;
                const int sampleOffset = static_cast<int>(randomState
                    % static_cast<quint32>(expected.length()));
                const int sampleLength = std::min(17, expected.length() - sampleOffset);
                QCOMPARE(document.text(sampleOffset, sampleLength),
                         expected.mid(sampleOffset, sampleLength));
            }
        }
    }

    QCOMPARE(document.allText(), expected);
    QCOMPARE(document.lineCount(), expectedLineCount(expected));
}

void EditorCoreTests::workspaceTaskManagerRejectsConcurrentWork()
{
    WorkspaceTaskManager tasks;
    QSemaphore firstStarted;
    QSemaphore releaseFirst;
    QSemaphore secondStarted;
    QSignalSpy rejectedSpy(
        &tasks, &WorkspaceTaskManager::taskRejected);

    const int firstTaskId = tasks.submit<int>(
        WorkspaceTaskType::Search,
        this,
        [&firstStarted, &releaseFirst](TaskContext&) {
            firstStarted.release();
            releaseFirst.acquire();
            return 1;
        },
        [](int) {});
    const int secondTaskId = tasks.submit<int>(
        WorkspaceTaskType::Load,
        this,
        [&secondStarted](TaskContext&) {
            secondStarted.release();
            return 2;
        },
        [](int) {});

    QVERIFY(firstTaskId > 0);
    QCOMPARE(secondTaskId, -1);
    QCOMPARE(rejectedSpy.count(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(firstStarted.available(), 1, 2000);
    QTest::qWait(50);
    QCOMPARE(secondStarted.available(), 0);
    releaseFirst.release();
    QTRY_COMPARE_WITH_TIMEOUT(tasks.activeTaskCount(), 0, 5000);

    QCOMPARE(tasks.threadLimit(), 1);
    QCOMPARE(tasks.peakTaskCount(), 1);
}

void EditorCoreTests::
workspaceTaskManagerRetainsCanceledTaskUntilWorkerFinishes()
{
    WorkspaceTaskManager tasks;
    QSemaphore started;
    QSemaphore releaseWorker;
    bool completionCalled = false;
    QObject* owner = new QObject;

    const int taskId = tasks.submit<int>(
        WorkspaceTaskType::Search,
        owner,
        [&started, &releaseWorker](TaskContext& context) {
            started.release();
            releaseWorker.acquire();
            return context.isCanceled() ? 1 : 0;
        },
        [&completionCalled](int) {
            completionCalled = true;
        });
    QVERIFY(taskId > 0);
    QTRY_COMPARE_WITH_TIMEOUT(started.available(), 1, 2000);

    delete owner;
    QCOMPARE(tasks.activeTaskCount(), 1);
    QVERIFY(tasks.isBusy());
    releaseWorker.release();
    QTRY_COMPARE_WITH_TIMEOUT(tasks.activeTaskCount(), 0, 5000);
    QVERIFY(!completionCalled);
}

void EditorCoreTests::editorErrorUtilMapsStableMessages()
{
    QVERIFY(EditorErrorUtil::toText(
        EditorErrorCode::None).isEmpty());
    QVERIFY(!EditorErrorUtil::toText(
        EditorErrorCode::TaskBusy).isEmpty());
    QVERIFY(!EditorErrorUtil::toText(
        EditorErrorCode::OperationTooLarge).isEmpty());
    QVERIFY(!EditorErrorUtil::toText(
        EditorErrorCode::SavePathConflictsWithTarget).isEmpty());
    QVERIFY(EditorErrorUtil::toText(
        EditorErrorCode::TaskBusy)
        != EditorErrorUtil::toText(
            EditorErrorCode::OperationTooLarge));
}

void EditorCoreTests::consecutiveTypingUsesBoundedRopeLeaves()
{
    EditorSession session;
    session.initialize(makeDocument(QString()));

    QString typed;
    typed.reserve(2000);
    for (int i = 0; i < 2000; ++i) {
        const QChar ch = QLatin1Char('a' + (i % 26));
        typed.append(ch);
        session.insertText(QString(ch));
    }

    QCOMPARE(session.document()->allText(), typed);
    QVERIFY(snapshotMaximumChunkLength(
                session.document()->createSnapshot()) <= 2048);

    session.undo();
    QCOMPARE(session.document()->allText(), QString());

    session.redo();
    QCOMPARE(session.document()->allText(), typed);
    QVERIFY(snapshotMaximumChunkLength(
                session.document()->createSnapshot()) <= 2048);
}

void EditorCoreTests::sessionUndoRedoPropertiesTrackHistoryBranches()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("G54\n")));
    QSignalSpy historySpy(&session, &EditorSession::historyChanged);

    QVERIFY(!session.canUndo());
    QVERIFY(!session.canRedo());

    session.insertText(QStringLiteral("N10 "));
    QVERIFY(session.canUndo());
    QVERIFY(!session.canRedo());

    session.undo();
    QVERIFY(!session.canUndo());
    QVERIFY(session.canRedo());

    session.redo();
    QVERIFY(session.canUndo());
    QVERIFY(!session.canRedo());

    session.undo();
    session.insertText(QStringLiteral("N20 "));
    QVERIFY(session.canUndo());
    QVERIFY(!session.canRedo());
    QVERIFY(historySpy.count() >= 5);
}

void EditorCoreTests::disabledSessionCanClearSelection()
{
    EditorSession session;
    QVERIFY(session.initialize(
        makeDocument(QStringLiteral("G54\n"))));
    session.cursor()->selectRange(0, 3);
    QVERIFY(session.hasSelection());

    session.setEnabled(false);
    session.clearSelection();
    QVERIFY(!session.hasSelection());
}

void EditorCoreTests::documentLengthLimitAcceptsExactBoundary()
{
    DocumentModel document;
    const EditorErrorCode error = document.initialize(
        makeSizedLineDocument(
            static_cast<int>(
                EditorLimits::MaximumDocumentQChars)));
    QCOMPARE(error, EditorErrorCode::None);
    QCOMPARE(document.length(),
             static_cast<int>(EditorLimits::MaximumDocumentQChars));
}

void EditorCoreTests::documentGrowthLimitRejectsAllGrowthPaths()
{
    EditorSession session;
    const int initialCharacters = static_cast<int>(
        EditorLimits::MaximumDocumentQChars
        - EditorLimits::MaximumInteractiveQChars / 2);
    QVERIFY(session.initialize(
        makeSizedLineDocument(initialCharacters)));
    QSignalSpy rejectedSpy(&session, &EditorSession::errorOccurred);
    const QString growth = makeBoundedLinesText(
        EditorLimits::maximumSelectionQChars());

    session.insertText(growth);
    QCOMPARE(session.document()->length(), initialCharacters);

    session.replaceRange(0, 0, growth);
    QCOMPARE(session.document()->length(), initialCharacters);

    session.replaceRanges(
        { qMakePair(0, 1), qMakePair(2, 1) }, growth);
    QCOMPARE(session.document()->length(), initialCharacters);

    QCOMPARE(rejectedSpy.count(), 3);
    QVERIFY(!session.canUndo());
    QVERIFY(!session.isDirty());
}

void EditorCoreTests::documentGrowthLimitAllowsNonGrowingEditsAndHistory()
{
    EditorSession session;
    QVERIFY(session.initialize(makeDocument(QStringLiteral("12345678"))));
    QSignalSpy rejectedSpy(&session, &EditorSession::errorOccurred);

    session.cursor()->selectRange(6, 8);
    session.insertText(QStringLiteral("WXYZ"));
    QCOMPARE(session.document()->allText(), QStringLiteral("123456WXYZ"));
    QCOMPARE(session.document()->length(), 10);

    session.undo();
    QCOMPARE(session.document()->allText(), QStringLiteral("12345678"));
    session.redo();
    QCOMPARE(session.document()->allText(), QStringLiteral("123456WXYZ"));

    session.replaceRange(0, 2, QStringLiteral("AB"));
    QCOMPARE(session.document()->length(), 10);
    session.cursor()->selectRange(8, 10);
    session.deleteForward();
    QCOMPARE(session.document()->length(), 8);
    session.undo();
    QCOMPARE(session.document()->length(), 10);
    QCOMPARE(rejectedSpy.count(), 0);

}

void EditorCoreTests::workspaceForwardsDocumentGrowthLimitError()
{
    EditorWorkspace workspace;
    workspace.createNewDocument();
    auto* session = qobject_cast<EditorSession*>(workspace.sessionAt(0));
    QVERIFY(session);
    QSignalSpy errorSpy(&workspace, &EditorWorkspace::errorOccurred);

    session->insertText(QString(EditorLimits::maximumSelectionQChars() + 1,
                                QLatin1Char('A')));

    QCOMPARE(session->document()->length(), 0);
    QCOMPARE(errorSpy.count(), 1);
    QCOMPARE(
        qvariant_cast<EditorErrorCode>(
            errorSpy.first().first()),
        EditorErrorCode::OperationTooLarge);
}

void EditorCoreTests::dirtyStateTracksUndoRedoAndSavedHistoryNode()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("G54\n")));
    QSignalSpy dirtySpy(&session, &EditorSession::dirtyChanged);

    QVERIFY(!session.isDirty());
    session.insertText(QStringLiteral("A"));
    const int editedState = session.document()->contentStateId();
    QVERIFY(session.isDirty());

    session.undo();
    QVERIFY(!session.isDirty());
    QCOMPARE(session.document()->contentStateId(), session.document()->savedContentStateId());

    session.redo();
    QVERIFY(session.isDirty());
    QCOMPARE(session.document()->contentStateId(), editedState);

    const TextSnapshot savedSnapshot = session.createSaveSnapshot();
    session.markSaved(savedSnapshot.revision, savedSnapshot.contentStateId);
    QVERIFY(!session.isDirty());

    session.undo();
    QVERIFY(session.isDirty());
    session.redo();
    QVERIFY(!session.isDirty());

    session.undo();
    session.insertText(QStringLiteral("B"));
    QVERIFY(session.isDirty());
    QVERIFY(!session.canRedo());
    QVERIFY(session.document()->contentStateId() != savedSnapshot.contentStateId);
    QVERIFY(dirtySpy.count() >= 6);
}

void EditorCoreTests::standardClipboardShortcutsAreIgnored()
{
    EditorClipboard clipboard;
    QVERIFY(clipboard.setText(QStringLiteral("sentinel")));
    EditorSession session(nullptr, &clipboard);
    session.initialize(makeDocument(QStringLiteral("G54\nM30\n")));
    session.cursor()->selectRange(0, 3);

    const QString qmlPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    QQmlEngine engine;
    QQmlComponent component(
        &engine, QUrl::fromLocalFile(qmlPath));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QQuickItem* view =
        qobject_cast<QQuickItem*>(object.get());
    QVERIFY(view);
    view->setSize(QSizeF(640.0, 180.0));
    QVERIFY(view->setProperty(
        "session",
        QVariant::fromValue(
            static_cast<QObject*>(&session))));
    QVERIFY(view->setProperty("editorActive", true));
    QCoreApplication::processEvents();
    QObject* editor = view->findChild<QObject*>(
        QStringLiteral("activeEditor"));
    QVERIFY(editor);

    const QString original = session.document()->allText();
    QKeyEvent copyEvent(QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier);
    QCoreApplication::sendEvent(editor, &copyEvent);
    QVERIFY(copyEvent.isAccepted());
    QCOMPARE(clipboard.text(), QStringLiteral("sentinel"));

    QKeyEvent cutEvent(QEvent::KeyPress, Qt::Key_X, Qt::ControlModifier);
    QCoreApplication::sendEvent(editor, &cutEvent);
    QVERIFY(cutEvent.isAccepted());

    QKeyEvent undoEvent(QEvent::KeyPress, Qt::Key_Z, Qt::ControlModifier);
    QCoreApplication::sendEvent(editor, &undoEvent);
    QVERIFY(undoEvent.isAccepted());
    QCOMPARE(session.document()->allText(), original);
    QCOMPARE(session.cursor()->selectionStart(), 0);
    QCOMPARE(session.cursor()->selectionEnd(), 3);
}

void EditorCoreTests::internalClipboardRejectsOversizedTextWithoutReplacingContent()
{
    EditorClipboard clipboard;
    QVERIFY(clipboard.setText(QStringLiteral("kept")));

    const QString oversized = makeBoundedLinesText(
        EditorLimits::MaximumClipboardQChars + 1);
    QVERIFY(!clipboard.setText(oversized));
    QCOMPARE(clipboard.text(), QStringLiteral("kept"));

    EditorSession session(nullptr, &clipboard);
    session.initialize(makeDocument(oversized));
    session.cursor()->selectRange(0, oversized.length());
    QSignalSpy errorSpy(&session, &EditorSession::errorOccurred);
    session.copySelection();

    QCOMPARE(errorSpy.count(), 1);
    QCOMPARE(clipboard.text(), QStringLiteral("kept"));
}

void EditorCoreTests::internalClipboardSurvivesSourceSessionDestruction()
{
    EditorClipboard clipboard;
    {
        EditorSession source(nullptr, &clipboard);
        source.initialize(makeDocument(QStringLiteral("G54\nM30\n")));
        source.cursor()->selectRange(0, 4);
        source.copySelection();
        QCOMPARE(clipboard.text(), QStringLiteral("G54\n"));
    }

    EditorSession target(nullptr, &clipboard);
    target.initialize(makeDocument(QStringLiteral("M30\n")));
    target.cursor()->setPosition(0);
    target.paste();
    QCOMPARE(target.document()->allText(), QStringLiteral("G54\nM30\n"));
}

void EditorCoreTests::internalClipboardCrossSessionCopyPasteAndUndo()
{
    EditorClipboard clipboard;
    EditorSession source(nullptr, &clipboard);
    source.initialize(makeDocument(QStringLiteral("G54\n")));
    source.cursor()->selectRange(0, source.document()->length());
    source.copySelection();

    EditorSession target(nullptr, &clipboard);
    target.initialize(makeDocument(QStringLiteral("OLD\nM30\n")));
    target.cursor()->selectRange(0, 4);
    target.paste();
    QCOMPARE(target.document()->allText(), QStringLiteral("G54\nM30\n"));

    target.undo();
    QCOMPARE(target.document()->allText(), QStringLiteral("OLD\nM30\n"));
    QCOMPARE(target.cursor()->selectionStart(), 0);
    QCOMPARE(target.cursor()->selectionEnd(), 4);

    target.redo();
    QCOMPARE(target.document()->allText(), QStringLiteral("G54\nM30\n"));
}

void EditorCoreTests::internalClipboardCutPasteAndUndoRestoreSelection()
{
    EditorClipboard clipboard;
    EditorSession session(nullptr, &clipboard);
    session.initialize(makeDocument(QStringLiteral("G54\nM30\n")));
    session.cursor()->selectRange(0, 4);

    session.cutSelection();
    QCOMPARE(clipboard.text(), QStringLiteral("G54\n"));
    QCOMPARE(session.document()->allText(), QStringLiteral("M30\n"));

    session.paste();
    QCOMPARE(session.document()->allText(), QStringLiteral("G54\nM30\n"));
    session.undo();
    QCOMPARE(session.document()->allText(), QStringLiteral("M30\n"));
    session.undo();
    QCOMPARE(session.document()->allText(), QStringLiteral("G54\nM30\n"));
    QCOMPARE(session.cursor()->selectionStart(), 0);
    QCOMPARE(session.cursor()->selectionEnd(), 4);
}

void EditorCoreTests::emptyInternalClipboardPasteHasNoEffect()
{
    EditorClipboard clipboard;
    EditorSession session(nullptr, &clipboard);
    session.initialize(makeDocument(QStringLiteral("G54\n")));
    session.cursor()->setPosition(2);

    session.paste();

    QCOMPARE(session.document()->allText(), QStringLiteral("G54\n"));
    QCOMPARE(session.cursor()->position(), 2);
    QVERIFY(!session.canUndo());
}

void EditorCoreTests::nativeTextEditHandlesInputMethodCompositionAndReplacement()
{
    EditorSession session;
    QVERIFY(session.initialize(
        makeDocument(QStringLiteral("G54 "))));
    session.setCursorAtLineColumn(0, 4, false);

    const QString qmlPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    QQmlEngine engine;
    QQmlComponent component(
        &engine, QUrl::fromLocalFile(qmlPath));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QQuickItem* view =
        qobject_cast<QQuickItem*>(object.get());
    QVERIFY(view);
    QQuickWindow window;
    window.setGeometry(0, 0, 640, 180);
    view->setParentItem(window.contentItem());
    view->setSize(QSizeF(640.0, 180.0));
    QVERIFY(view->setProperty(
        "session",
        QVariant::fromValue(
            static_cast<QObject*>(&session))));
    QVERIFY(view->setProperty("editorActive", true));
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.isExposed(), 5000);

    QObject* editor = view->findChild<QObject*>(
        QStringLiteral("activeEditor"));
    QVERIFY(editor);
    QQuickItem* editorItem =
        qobject_cast<QQuickItem*>(editor);
    QVERIFY(editorItem);
    editorItem->forceActiveFocus();

    QKeyEvent shiftedText(
        QEvent::KeyPress,
        Qt::Key_A,
        Qt::ShiftModifier,
        QStringLiteral("A"));
    QCoreApplication::sendEvent(editor, &shiftedText);
    QTRY_COMPARE_WITH_TIMEOUT(
        session.document()->allText(),
        QStringLiteral("G54 A"),
        1000);
    session.undo();
    QTRY_COMPARE_WITH_TIMEOUT(
        session.document()->allText(),
        QStringLiteral("G54 "),
        1000);
    session.setCursorAtLineColumn(0, 4, false);
    QCoreApplication::processEvents();

    QKeyEvent shiftedLeft(
        QEvent::KeyPress,
        Qt::Key_Left,
        Qt::ShiftModifier);
    QCoreApplication::sendEvent(editor, &shiftedLeft);
    QVERIFY(shiftedLeft.isAccepted());
    QCOMPARE(session.cursor()->position(), 4);
    QVERIFY(!session.cursor()->hasSelection());

    QList<QInputMethodEvent::Attribute> attributes;
    attributes.append(QInputMethodEvent::Attribute(
        QInputMethodEvent::Cursor, 2, 1, QVariant()));
    QInputMethodEvent preedit(
        QStringLiteral("zhong"), attributes);
    QCoreApplication::sendEvent(editor, &preedit);
    QVERIFY(preedit.isAccepted());
    QCOMPARE(session.document()->allText(),
             QStringLiteral("G54 "));
    QVERIFY(!session.canUndo());

    QInputMethodEvent commit;
    commit.setCommitString(QStringLiteral("\u4E2D"));
    QCoreApplication::sendEvent(editor, &commit);
    QVERIFY(commit.isAccepted());
    QTRY_COMPARE_WITH_TIMEOUT(
        session.document()->allText(),
        QStringLiteral("G54 \u4E2D"),
        1000);
    QVERIFY(session.canUndo());
    session.undo();
    QCOMPARE(session.document()->allText(),
             QStringLiteral("G54 "));
    session.redo();
    QCOMPARE(session.document()->allText(),
             QStringLiteral("G54 \u4E2D"));

    QVERIFY(session.initialize(
        makeDocument(QStringLiteral("ABCDE"))));
    session.setCursorAtLineColumn(0, 3, false);
    QCoreApplication::processEvents();
    QInputMethodEvent replacement;
    replacement.setCommitString(
        QStringLiteral("X"), -2, 2);
    QCoreApplication::sendEvent(editor, &replacement);
    QTRY_COMPARE_WITH_TIMEOUT(
        session.document()->allText(),
        QStringLiteral("AXDE"),
        1000);
    session.undo();
    QCOMPARE(session.document()->allText(),
             QStringLiteral("ABCDE"));
    window.hide();
}

void EditorCoreTests::nativeTextEditInputContextStaysBoundedOnLargeDocument()
{
    QString text;
    const QString line =
        QStringLiteral("N000000 G01 X1 Y1\n");
    while (text.length() < 10 * 1024 * 1024) {
        text += line;
    }
    EditorSession session;
    QVERIFY(session.initialize(makeDocument(text)));
    session.setCursorAtLineColumn(
        session.document()->lineCount() / 2,
        5,
        false);

    const QString qmlPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    QQmlEngine engine;
    QQmlComponent component(
        &engine, QUrl::fromLocalFile(qmlPath));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QQuickItem* view =
        qobject_cast<QQuickItem*>(object.get());
    QVERIFY(view);
    view->setSize(QSizeF(800.0, 400.0));
    QVERIFY(view->setProperty(
        "session",
        QVariant::fromValue(
            static_cast<QObject*>(&session))));
    QVERIFY(view->setProperty("editorActive", true));
    QCoreApplication::processEvents();
    QObject* editor = view->findChild<QObject*>(
        QStringLiteral("activeEditor"));
    QVERIFY(editor);

    QElapsedTimer timer;
    timer.start();
    QInputMethodQueryEvent queryEvent(
        Qt::ImSurroundingText
        | Qt::ImCursorPosition
        | Qt::ImCursorRectangle);
    QCoreApplication::sendEvent(editor, &queryEvent);
    verifyElapsedBelow(
        "native TextEdit input method query",
        timer.elapsed(),
        100);
    const QString surrounding =
        queryEvent.value(
            Qt::ImSurroundingText).toString();
    QVERIFY(surrounding.length()
            <= EditorLimits::MaximumLineQChars);
    QVERIFY(queryEvent.value(
        Qt::ImCursorRectangle).toRectF().isValid());
}

void EditorCoreTests::snapshotStaysStableAfterCoalescedAppend()
{
    EditorSession session;
    session.initialize(makeDocument(QString()));

    session.insertText(QStringLiteral("a"));
    session.insertText(QStringLiteral("b"));
    session.insertText(QStringLiteral("c"));
    const TextSnapshot snapshot = session.document()->createSnapshot();
    QCOMPARE(snapshotText(snapshot), QStringLiteral("abc"));

    session.insertText(QStringLiteral("d"));
    session.insertText(QStringLiteral("e"));
    session.insertText(QStringLiteral("f"));

    QCOMPARE(session.document()->allText(), QStringLiteral("abcdef"));
    QCOMPARE(snapshotText(snapshot), QStringLiteral("abc"));
    QCOMPARE(snapshotText(session.document()->createSnapshot()),
             QStringLiteral("abcdef"));
}

void EditorCoreTests::growingRopeSplitsAtLeafLimit()
{
    DocumentModel document;
    document.initialize(makeDocument(QString()));

    QString block(
        makeBoundedLinesText(
            static_cast<int>(
                EditorLimits::MaximumInteractiveQChars)));
    block[block.length() - 1] = QLatin1Char('A');
    QVERIFY(applyDocumentEdit(document, 0, 0, block).applied);
    block.clear();

    QVERIFY(applyDocumentEdit(
        document, document.length(), 0, QStringLiteral("B")).applied);

    const TextSnapshot snapshot = document.createSnapshot();
    QVERIFY(snapshotChunkCount(snapshot) > 1);
    QVERIFY(snapshotMaximumChunkLength(snapshot) <= 2048);
    QCOMPARE(snapshotText(snapshot).right(2), QStringLiteral("AB"));
}

void EditorCoreTests::textSliceStaysStableAfterCoalescedAppend()
{
    DocumentModel document;
    document.initialize(makeDocument(QString()));
    UndoManager history;
    SelectionRange before;
    SelectionRange after;
    after.anchor = 3;
    after.head = 3;
    QVERIFY(history.execute(
        EditCommand::replace(
            document, 0, 0, QStringLiteral("abc"), before, after),
        document).applied);
    QVERIFY(applyDocumentEdit(
        document, 3, 0, QStringLiteral("def")).applied);
    QCOMPARE(document.allText(), QStringLiteral("abcdef"));
    QVERIFY(history.undo(document).applied);
    QCOMPARE(document.allText(), QStringLiteral("def"));
}

void EditorCoreTests::textSliceCachesRelativeLineStartsForUndo()
{
    DocumentModel document;
    document.initialize(makeDocument(QStringLiteral("A\nBC\nD")));

    UndoManager history;
    SelectionRange before;
    before.anchor = 1;
    before.head = 5;
    SelectionRange after;
    after.anchor = 1;
    after.head = 1;
    QVERIFY(history.execute(
        EditCommand::replace(
            document, 1, 4, QString(), before, after),
        document).applied);
    QCOMPARE(document.allText(), QStringLiteral("AD"));
    QCOMPARE(document.lineCount(), 1);
    QVERIFY(history.undo(document).applied);
    QCOMPARE(document.allText(), QStringLiteral("A\nBC\nD"));
    QCOMPARE(document.lineCount(), 3);
    QCOMPARE(document.lineStartOffset(1), 2);
    QCOMPARE(document.lineStartOffset(2), 5);
}

void EditorCoreTests::undoHistoryRetainsAtMostConfiguredCommandCount()
{
    DocumentModel document;
    document.initialize(makeDocument(QStringLiteral("A")));
    UndoManager undoManager;
    constexpr int totalCommands = 5000;

    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < totalCommands; ++i) {
        SelectionRange selection;
        SelectionRange after;
        after.anchor = 1;
        after.head = 1;
        const QString replacement = (i % 2) == 0
            ? QStringLiteral("B") : QStringLiteral("A");
        undoManager.execute(
            EditCommand::replace(document,
                                 0,
                                 1,
                                 replacement,
                                 selection,
                                 after),
            document);
    }
    verifyElapsedBelow("long-session undo count trimming", timer.elapsed(), 1500);

    QCOMPARE(undoManager.undoCommandCount(),
             EditorLimits::MaximumUndoCommandCount);
    QCOMPARE(undoManager.redoCommandCount(), 0);

    for (int i = 0; i < EditorLimits::MaximumUndoCommandCount; ++i) {
        QVERIFY(undoManager.undo(document).applied);
    }
    QCOMPARE(undoManager.undoCommandCount(), 0);
    QCOMPARE(undoManager.redoCommandCount(),
             EditorLimits::MaximumUndoCommandCount);

    SelectionRange selection;
    SelectionRange after;
    after.anchor = 1;
    after.head = 1;
    const QString replacement = document.text(0, 1)
            == QStringLiteral("A")
        ? QStringLiteral("B") : QStringLiteral("A");
    undoManager.execute(
        EditCommand::replace(
            document, 0, 1, replacement, selection, after),
        document);
    QCOMPARE(undoManager.undoCommandCount(), 1);
    QCOMPARE(undoManager.redoCommandCount(), 0);
}


void EditorCoreTests::fragmented100MiBDocumentConsecutiveTypingAndUndoStayBounded()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    EditorSession session;
    session.initialize(loaded);

    const int originalLength = session.document()->length();
    const int fragmentCount = 2500;
    for (int i = 0; i < fragmentCount; ++i) {
        const int offset = 1024 + i * 4096 + i;
        QVERIFY(applyDocumentEdit(
            *session.mutableDocumentForTests(),
            offset,
            0,
            QStringLiteral("X")).applied);
    }
    QCOMPARE(session.document()->length(), originalLength + fragmentCount);

    const int typingOffset = 512;
    const int typedCount = 8000;
    session.cursor()->selectRange(typingOffset, typingOffset);

    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < typedCount; ++i) {
        session.insertText(QStringLiteral("Z"));
    }
    verifyElapsedBelow("fragmented 100MiB consecutive typing", timer.elapsed(), 8000);

    QCOMPARE(session.document()->length(), originalLength + fragmentCount + typedCount);
    QCOMPARE(session.document()->text(typingOffset, typedCount), QString(typedCount, QLatin1Char('Z')));

    timer.restart();
    session.undo();
    verifyElapsedBelow("fragmented 100MiB typing undo", timer.elapsed(), 1000);
    QCOMPARE(session.document()->length(), originalLength + fragmentCount);

    timer.restart();
    session.redo();
    verifyElapsedBelow("fragmented 100MiB typing redo", timer.elapsed(), 1000);
    QCOMPARE(session.document()->length(), originalLength + fragmentCount + typedCount);
    QCOMPARE(session.document()->text(typingOffset, typedCount), QString(typedCount, QLatin1Char('Z')));
}

void EditorCoreTests::fragmented100MiBDocumentConsecutiveDeletesCoalesceAndUndo()
{
    EditorSession session;
    session.initialize(makeLargeChunkedDocument());
    const int originalLength = session.document()->length();
    const int originalLineCount = session.document()->lineCount();

    constexpr int deleteCount = 1024;
    const int deleteEnd = session.document()->length() / 2;
    session.cursor()->setPosition(deleteEnd);
    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < deleteCount; ++i) {
        session.deleteBackward();
    }
    verifyElapsedBelow("100MiB coalesced backward delete", timer.elapsed(), 1500);
    QCOMPARE(session.document()->length(), originalLength - deleteCount);

    session.undo();
    QCOMPARE(session.document()->length(), originalLength);
    QCOMPARE(session.document()->lineCount(), originalLineCount);
    session.redo();
    QCOMPARE(session.document()->length(), originalLength - deleteCount);
    session.undo();
    QCOMPARE(session.document()->length(), originalLength);

    session.cursor()->setPosition(deleteEnd - deleteCount / 2);
    timer.restart();
    for (int i = 0; i < deleteCount; ++i) {
        session.deleteForward();
    }
    verifyElapsedBelow("100MiB coalesced forward delete", timer.elapsed(), 1500);
    QCOMPARE(session.document()->length(), originalLength - deleteCount);

    session.undo();
    QCOMPARE(session.document()->length(), originalLength);
    QCOMPARE(session.document()->lineCount(), originalLineCount);
    session.redo();
    QCOMPARE(session.document()->length(), originalLength - deleteCount);
    session.undo();
    QCOMPARE(session.document()->length(), originalLength);
}


void EditorCoreTests::fragmented100MiBDocumentRandomEditsStayInteractive()
{
    DocumentModel document;
    document.initialize(makeLargeChunkedDocument());
    const int documentLength = document.length();
    constexpr int fragmentCount = 8000;
    for (int i = 0; i < fragmentCount; ++i) {
        const int offset = 1 + static_cast<int>((static_cast<quint64>(i) * 104729ULL) % (documentLength - 2));
        QVERIFY(applyDocumentEdit(
            document, offset, 1, QStringLiteral("A")).applied);
    }
    QCOMPARE(document.length(), documentLength);

    quint32 state = 0x9e3779b9U;
    QElapsedTimer timer;
    timer.start();
    constexpr int editCount = 1000;
    for (int i = 0; i < editCount; ++i) {
        state = state * 1664525U + 1013904223U;
        const int offset = 1 + static_cast<int>(state % static_cast<quint32>(documentLength - 2));
        QVERIFY(applyDocumentEdit(
            document, offset, 1, QStringLiteral("Z")).applied);
        QCOMPARE(document.text(offset, 1), QStringLiteral("Z"));
    }
    verifyElapsedBelow("fragmented 100MiB random edits", timer.elapsed(), 1000);
    QCOMPARE(document.length(), documentLength);
}

void EditorCoreTests::sustainedRandomEditsInHighlyFragmented100MiBDocumentStayBounded()
{
    DocumentModel document;
    document.initialize(makeLargeChunkedDocument());
    const int documentLength = document.length();
    constexpr int initialEditCount = 20000;
    for (int i = 0; i < initialEditCount; ++i) {
        const int offset = 1 + static_cast<int>((static_cast<quint64>(i) * 104729ULL)
                                                % (documentLength - 2));
        QVERIFY(applyDocumentEdit(
            document, offset, 1, QStringLiteral("A")).applied);
    }
    QCOMPARE(document.length(), documentLength);

    quint32 randomState = 0x243f6a88U;
    QElapsedTimer timer;
    timer.start();
    constexpr int sustainedEditCount = 20000;
    for (int i = 0; i < sustainedEditCount; ++i) {
        randomState = randomState * 1664525U + 1013904223U;
        const int offset = 1 + static_cast<int>(randomState
                                                % static_cast<quint32>(documentLength - 2));
        QVERIFY(applyDocumentEdit(
            document, offset, 1, QStringLiteral("Z")).applied);
        if ((i & 255) == 0) {
            QCOMPARE(document.text(offset, 1), QStringLiteral("Z"));
        }
    }
    verifyElapsedBelow("sustained fragmented 100MiB random edits", timer.elapsed(), 10000);
    QCOMPARE(document.length(), documentLength);
}

void EditorCoreTests::largeChunkedDocumentCoreOperationsStayBounded()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    const int originalLength =
        loaded.chunks.size() * loaded.chunks.first().length();
    const int originalLineCount = loadedDocumentLineCount(loaded);
    QVERIFY(originalLength >= 40 * 1024 * 1024);

    QElapsedTimer timer;
    timer.start();
    TestEditorSession session;
    session.initialize(loaded);
    verifyElapsedBelow("large document initialize", timer.elapsed(), 5000);

    QCOMPARE(session.document()->length(), originalLength);
    QCOMPARE(session.document()->lineCount(), originalLineCount);
    QCOMPARE(session.document()->lineStartOffset(1), 80);
    QCOMPARE(session.document()->lineStartOffset(originalLineCount - 1), originalLength);

    timer.restart();
    for (int i = 0; i < 128; ++i) {
        session.insertText(QStringLiteral("A"));
    }
    verifyElapsedBelow("large document front typing", timer.elapsed(), 1000);

    QCOMPARE(session.document()->length(), originalLength + 128);
    QCOMPARE(session.document()->lineStartOffset(1), 208);
    QCOMPARE(session.document()->lineStartOffset(originalLineCount - 1), originalLength + 128);

    timer.restart();
    const TextSnapshot snapshot = session.document()->createSnapshot();
    verifyElapsedBelow("large document snapshot", timer.elapsed(), 1000);
    QCOMPARE(snapshot.revision, session.document()->revision());
    QCOMPARE(snapshot.content.length(), session.document()->length());
    QVERIFY(snapshotMaximumChunkLength(snapshot) <= 2048);

    timer.restart();
    session.findText(QStringLiteral("G"));
    verifyElapsedBelow("large document limited search", timer.elapsed(), 1000);
    QVERIFY(session.searchState()->totalMatchCount() > 1000);
    QCOMPARE(session.searchState()->cachedMatchCount(), 1000);
    QVERIFY(!session.searchState()->hasCompleteMatchSet());

    timer.restart();
    session.undo();
    verifyElapsedBelow("large document undo typing", timer.elapsed(), 1000);
    QCOMPARE(session.document()->length(), originalLength);
    QCOMPARE(session.document()->lineStartOffset(1), 80);
    QCOMPARE(session.document()->lineStartOffset(originalLineCount - 1), originalLength);
}

void EditorCoreTests::largeChunkedDocumentFrontNewlinesUndoRedoStayBounded()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    const int originalLength =
        loaded.chunks.size() * loaded.chunks.first().length();
    const int originalLineCount = loadedDocumentLineCount(loaded);

    EditorSession session;
    session.initialize(loaded);

    QElapsedTimer timer;
    timer.start();
    constexpr int newlineCount = 1000;
    for (int i = 0; i < newlineCount; ++i) {
        session.insertText(QStringLiteral("\n"));
    }
    verifyElapsedBelow("100MiB front newline insertion", timer.elapsed(), 1500);
    QCOMPARE(session.document()->length(), originalLength + newlineCount);
    QCOMPARE(session.document()->lineCount(), originalLineCount + newlineCount);
    QCOMPARE(session.document()->lineStartOffset(newlineCount), newlineCount);
    QCOMPARE(session.document()->lineStartOffset(newlineCount + 1), newlineCount + 80);

    timer.restart();
    for (int i = 0; i < newlineCount; ++i) {
        session.undo();
    }
    verifyElapsedBelow("100MiB undo front newlines", timer.elapsed(), 1000);
    const int retainedNewlines = newlineCount - EditorLimits::MaximumUndoCommandCount;
    QCOMPARE(session.document()->length(), originalLength + retainedNewlines);
    QCOMPARE(session.document()->lineCount(), originalLineCount + retainedNewlines);
    QCOMPARE(session.document()->lineStartOffset(retainedNewlines + 1), retainedNewlines + 80);

    timer.restart();
    for (int i = 0; i < newlineCount; ++i) {
        session.redo();
    }
    verifyElapsedBelow("100MiB redo front newlines", timer.elapsed(), 1000);
    QCOMPARE(session.document()->length(), originalLength + newlineCount);
    QCOMPARE(session.document()->lineCount(), originalLineCount + newlineCount);
    QCOMPARE(session.document()->lineStartOffset(newlineCount + 1), newlineCount + 80);
}

void EditorCoreTests::largeChunkedDocumentDeleteAllUndoRedoStayBounded()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    const int originalLength =
        loaded.chunks.size() * loaded.chunks.first().length();
    const int originalLineCount = loadedDocumentLineCount(loaded);

    EditorSession session;
    session.initialize(loaded);
    QSignalSpy errorSpy(&session, &EditorSession::errorOccurred);
    QCOMPARE(session.document()->length(), originalLength);
    QVERIFY(originalLength >= 40 * 1024 * 1024);

    QElapsedTimer timer;
    timer.start();
    session.cursor()->selectAll();
    session.deleteSelection();
    verifyElapsedBelow("100MiB delete-all rejection", timer.elapsed(), 250);
    QCOMPARE(errorSpy.count(), 1);
    QCOMPARE(session.document()->length(), originalLength);
    QCOMPARE(session.document()->lineCount(), originalLineCount);
    QCOMPARE(session.document()->lineStartOffset(1), 80);
    QCOMPARE(session.document()->lineStartOffset(originalLineCount - 1), originalLength);
    QVERIFY(!session.canUndo());
    QVERIFY(!session.canRedo());
}

void EditorCoreTests::oversizedMultiLineDeleteAllLeavesDocumentUnchanged()
{
    EditorSession session;
    QVERIFY(session.initialize(
        makeLargeChunkedDocument()));
    const int documentLength =
        session.document()->length();
    const int lineCount =
        session.document()->lineCount();
    QSignalSpy errorSpy(&session, &EditorSession::errorOccurred);
    session.cursor()->selectAll();
    session.deleteSelection();
    QCOMPARE(errorSpy.count(), 1);
    QCOMPARE(session.document()->length(), documentLength);
    QCOMPARE(session.document()->lineCount(), lineCount);
    QCOMPARE(session.document()->text(0, 1), QStringLiteral("A"));
    QVERIFY(!session.canUndo());
}

void EditorCoreTests::largeChunkedDocumentSelectionExtractionStaysBounded()
{
    EditorClipboard clipboard;
    EditorSession session(nullptr, &clipboard);
    session.initialize(makeLargeChunkedDocument());
    const int documentLength = session.document()->length();
    QVERIFY(documentLength >= 40 * 1024 * 1024);
    session.cursor()->selectAll();

    QElapsedTimer timer;
    timer.start();
    QSignalSpy errorSpy(&session, &EditorSession::errorOccurred);
    session.copySelection();
    verifyElapsedBelow("oversized selection rejection", timer.elapsed(), 100);
    QCOMPARE(errorSpy.count(), 1);
    QVERIFY(clipboard.isEmpty());
}

void EditorCoreTests::largeDocumentLineWindowStaysBounded()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    EditorSession session;
    QVERIFY(session.initialize(loaded));
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->setViewportMetrics(768.0, 30.0);

    const QVector<int> targetLines = {
        0,
        session.document()->lineCount() / 2,
        std::max(0, session.document()->lineCount() - 40)
    };

    for (const int targetLine : targetLines) {
        QElapsedTimer timer;
        timer.start();
        model->resetViewport();
        model->scrollByPixels(
            targetLine * model->lineHeight());
        model->refresh();
        verifyElapsedBelow(
            "large document line window refresh",
            timer.elapsed(),
            250);
        QVERIFY(model->rowCount()
                <= model->visibleLineCount() * 3 + 2);
        QVERIFY(model->windowStartLine() <= targetLine);
        QVERIFY(model->windowStartLine()
                    + model->rowCount()
                > targetLine);
    }
}

void EditorCoreTests::tenMiBHundredThousandLineEditingAndScrollStayResponsive()
{
    EditorSession session;
    QVERIFY(session.initialize(makeTenMiBHundredThousandLineDocument()));
    QCOMPARE(session.document()->lineCount(), 100001);

    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->setViewportMetrics(768.0, 30.0);

    QElapsedTimer timer;
    timer.start();
    constexpr int ScrollFrameCount = 300;
    for (int i = 0; i < ScrollFrameCount; ++i) {
        const qreal position =
            static_cast<qreal>((i * 7919) % 100000) / 99999.0;
        model->setVerticalScrollPosition(position);
        model->refresh();
        QVERIFY(model->rowCount()
                <= model->visibleLineCount() * 3 + 2);
    }
    verifyElapsedBelow("10MiB 100k-line windowed scroll",
                       timer.elapsed(),
                       3500);

    const int editOffset =
        session.document()->offsetFromLineColumn(50000, 20);
    session.cursor()->setPosition(editOffset);
    timer.restart();
    constexpr int TypedCharacterCount = 2000;
    for (int i = 0; i < TypedCharacterCount; ++i) {
        session.insertText(QStringLiteral("Z"));
    }
    verifyElapsedBelow("10MiB 100k-line consecutive typing",
                       timer.elapsed(),
                       300);
    QCOMPARE(session.document()->text(editOffset, TypedCharacterCount),
             QString(TypedCharacterCount, QLatin1Char('Z')));
}

void EditorCoreTests::largeDocumentWindowNavigationStaysBounded()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    EditorSession session;
    session.initialize(loaded);
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->setViewportMetrics(768.0, 30.0);

    const QVector<int> targetLines = {
        0,
        session.document()->lineCount() / 2,
        std::max(0, session.document()->lineCount() - 40)
    };

    for (const int targetLine : targetLines) {
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < 128; ++i) {
            model->resetViewport();
            model->scrollByPixels(
                targetLine * model->lineHeight());
            session.setCursorAtLineColumn(
                targetLine,
                std::min(
                    12,
                    session.document()->lineLength(targetLine)),
                false);
            model->refresh();
            QVERIFY(model->rowCount()
                    <= model->visibleLineCount() * 3 + 2);
            QCOMPARE(session.cursor()->line(), targetLine);
        }
        verifyElapsedBelow(
            "large document line-window navigation",
            timer.elapsed(),
            500);
    }
}

void EditorCoreTests::largeDocumentKeyboardNavigationStaysBounded()
{
    EditorSession session;
    session.initialize(makeLargeChunkedDocument());
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->setViewportMetrics(760.0, 30.0);

    const int middleLine = session.document()->lineCount() / 2;
    const int middleColumn = std::min(7, session.document()->lineLength(middleLine));
    session.cursor()->selectRange(
        session.document()->offsetFromLineColumn(middleLine, middleColumn),
        session.document()->offsetFromLineColumn(middleLine, middleColumn));
    session.moveCursorToLineStart();
    QCOMPARE(session.cursor()->position(), session.document()->lineStartOffset(middleLine));

    session.moveCursorToLineEnd();
    QCOMPARE(session.cursor()->position(), session.document()->lineEndOffset(middleLine));
    QVERIFY(!session.cursor()->hasSelection());

    const int pageLineCount =
        model->pageLineCount();
    const int startOffset = session.document()->offsetFromLineColumn(middleLine, middleColumn);
    session.cursor()->selectRange(startOffset, startOffset);
    session.moveCursorPageDown();
    QCOMPARE(session.document()->lineFromOffset(session.cursor()->position()),
             std::min(session.document()->lineCount() - 1, middleLine + pageLineCount));
    QCOMPARE(session.document()->columnFromOffset(session.cursor()->position()), middleColumn);

    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < 128; ++i) {
        session.moveCursorToLineEnd();
        session.moveCursorToLineStart();
    }
    verifyElapsedBelow("100MiB keyboard document navigation", timer.elapsed(), 500);
}

void EditorCoreTests::repeatedEdgeSelectionContinuesScrollingAndExtendingSelection()
{
    QString text;
    for (int i = 0; i < 1000; ++i) {
        text.append(QStringLiteral("N%1 G01 X1 Y1\n").arg(i));
    }
    EditorSession session;
    session.initialize(makeDocument(text));
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->setViewportMetrics(120.0, 30.0);
    session.setCursorAtLineColumn(0, 2, false);
    const int anchor = session.cursor()->selection().anchor;

    for (int i = 0; i < 30; ++i) {
        model->scrollByPixels(model->lineHeight());
        const int targetLine = std::min(
            session.document()->lineCount() - 1,
            model->lastVisibleLine());
        session.setCursorAtLineColumn(
            targetLine,
            session.document()->lineLength(targetLine),
            true);
    }

    QVERIFY(model->verticalScrollPosition() > 0.0);
    QVERIFY(session.cursor()->selection().head > anchor);
    QVERIFY(session.cursor()->selection().end() - session.cursor()->selection().start() > 100);
}

void EditorCoreTests::threadedQuickWindowSelectionStressStaysOnOwnedThreads()
{
    EditorSession session;
    QVERIFY(session.initialize(
        makeTenMiBHundredThousandLineDocument()));

    const QString qmlPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    QQmlEngine engine;
    QStringList warnings;
    connect(
        &engine,
        &QQmlEngine::warnings,
        this,
        [&](const QList<QQmlError>& errors) {
            for (const QQmlError& error : errors) {
                warnings.append(error.toString());
            }
        });
    QQmlComponent component(
        &engine, QUrl::fromLocalFile(qmlPath));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QQuickItem* item =
        qobject_cast<QQuickItem*>(object.get());
    QVERIFY(item);
    QQuickWindow window;
    window.setGeometry(0, 0, 640, 240);
    window.setOpacity(0.01);
    item->setParentItem(window.contentItem());
    item->setSize(QSizeF(640.0, 240.0));
    QVERIFY(item->setProperty(
        "session",
        QVariant::fromValue(
            static_cast<QObject*>(&session))));
    QVERIFY(item->setProperty("editorActive", true));
    QVERIFY(item->setProperty("selectionMode", true));

    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    QSignalSpy presentationSpy(
        model,
        &EditorLineWindowModel::activeLineChanged);
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.isExposed(), 5000);

    QTest::mousePress(
        &window,
        Qt::LeftButton,
        Qt::NoModifier,
        QPoint(120, 12));
    QTest::mouseMove(
        &window,
        QPoint(620, 238),
        50);
    QTest::qWait(1800);
    QTest::mouseRelease(
        &window,
        Qt::LeftButton,
        Qt::NoModifier,
        QPoint(620, 238));

    QVERIFY(session.cursor()->hasSelection());
    QVERIFY(model->verticalScrollPosition() > 0.0);
    QVERIFY(presentationSpy.count() > 10);
    QVERIFY2(
        warnings.isEmpty(),
        qPrintable(warnings.join(QLatin1Char('\n'))));
    window.hide();
}

void EditorCoreTests::edgeSelectionStopsAtConfiguredLimit()
{
    QString text;
    text.reserve(660000);
    for (int i = 0; i < 60000; ++i) {
        text.append(QStringLiteral("N00000000\n"));
    }
    EditorSession session;
    session.initialize(makeDocument(text));
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->setViewportMetrics(120.0, 30.0);
    session.cursor()->setPosition(0);
    model->scrollByPixels(
        55000 * model->lineHeight());

    session.setCursorAtLineColumn(
        55000,
        session.document()->lineLength(55000),
        true);
    QCOMPARE(
        session.cursor()->selectionEnd(),
        EditorLimits::maximumSelectionQChars());
}

void EditorCoreTests::largeDocumentVirtualScrollPositionStaysBounded()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    EditorSession session;
    session.initialize(loaded);
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->setViewportMetrics(768.0, 30.0);

    QVERIFY(model->verticalScrollSize() > 0.0);
    QVERIFY(model->verticalScrollSize() < 0.01);
    QCOMPARE(model->verticalScrollPosition(), 0.0);
    QVERIFY(model->scrollSummary().startsWith(QStringLiteral("1/")));

    model->setVerticalScrollPosition(0.5);
    QVERIFY(model->verticalScrollPosition() > 0.49);
    QVERIFY(model->verticalScrollPosition() < 0.51);
    const qreal contentHeight =
        session.document()->lineCount()
        * model->lineHeight();
    const qreal maxScrollY =
        contentHeight - 768.0;
    const int expectedMiddleLine =
        static_cast<int>(
            (maxScrollY * 0.5)
            / model->lineHeight());
    QVERIFY(qAbs(
        model->firstVisibleLine()
        - expectedMiddleLine) <= 4);

    model->setVerticalScrollPosition(2.0);
    QVERIFY(model->verticalScrollPosition() > 0.99);
    QVERIFY(model->lastVisibleLine()
            >= session.document()->lineCount() - 2);

    model->setVerticalScrollPosition(-1.0);
    QCOMPARE(model->verticalScrollPosition(), 0.0);
    QCOMPARE(model->firstVisibleLine(), 0);
}

void EditorCoreTests::maximumLineSelectionUsesBoundedPresentation()
{
    const QString text(
        EditorLimits::MaximumLineQChars,
        QLatin1Char('G'));
    EditorSession session;
    QVERIFY(session.initialize(makeDocument(text)));
    session.lineWindowModelForTests()
        ->setViewportMetrics(160.0, 30.0);
    session.cursor()->selectAll();

    QElapsedTimer timer;
    timer.start();
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->refresh();
    verifyElapsedBelow(
        "maximum line presentation refresh",
        timer.elapsed(),
        250);
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(
        model->data(
            model->index(0),
            EditorLineWindowModel::PlainTextRole)
            .toString()
            .length(),
        EditorLimits::MaximumLineQChars);
    QCOMPARE(
        model->data(
            model->index(0),
            EditorLineWindowModel::SelectionEndRole)
            .toInt(),
        EditorLimits::MaximumLineQChars);
}

void EditorCoreTests::nativeTextEditOwnsSearchGeometry()
{
    const QString text = QStringLiteral(
        "sfafasfgdsgdsgdddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddafgdssgdsg");
    EditorSession session;
    session.initialize(makeDocument(text));
    session.lineWindowModelForTests()
        ->setViewportMetrics(160.0, 30.0);
    TextDecoration match;
    match.offset = 81;
    match.length = 1;
    match.kind = DecorationKind::SearchMatch;
    session.decorationStore()->replace(
        DecorationSource::Search,
        session.document()->revision(),
        { match });
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->refresh();
    const QVariantList ranges = model->data(
        model->index(0),
        EditorLineWindowModel::SearchRangesRole).toList();
    QCOMPARE(ranges.size(), 1);
    const QVariantMap range = ranges.first().toMap();
    QCOMPARE(range.value(QStringLiteral("start")).toInt(), 81);
    QCOMPARE(range.value(QStringLiteral("end")).toInt(), 82);

    const QString qmlPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    QFile qml(qmlPath);
    QVERIFY(qml.open(QIODevice::ReadOnly));
    const QByteArray qmlContents = qml.readAll();
    QVERIFY(qmlContents.contains("displayText.positionAt("));
    QVERIFY(qmlContents.contains(
        "displayText.positionToRectangle("));
    QVERIFY(qmlContents.contains(
        "textFormat: TextEdit.PlainText"));
    QVERIFY(!qmlContents.contains("TextEdit.RichText"));
    QVERIFY(qmlContents.contains("selectionIncludesNewline"));
    QVERIFY(qmlContents.contains(
        "objectName: \"newlineSelectionHighlight\""));
}

void EditorCoreTests::qmlSemanticHighlightsUseFullLineGeometry()
{
    EditorSession session;
    QVERIFY(session.initialize(makeDocument(
        QStringLiteral("safasfasaf\n\nasf"))));
    session.cursor()->selectRange(0, 12);

    const QString qmlPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    QQmlEngine engine;
    QQmlComponent component(
        &engine, QUrl::fromLocalFile(qmlPath));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QQuickItem* view =
        qobject_cast<QQuickItem*>(object.get());
    QVERIFY(view);

    QQuickWindow window;
    window.setGeometry(0, 0, 640, 180);
    view->setParentItem(window.contentItem());
    view->setSize(QSizeF(640.0, 180.0));
    QVERIFY(view->setProperty(
        "session",
        QVariant::fromValue(
            static_cast<QObject*>(&session))));
    QVERIFY(view->setProperty("editorActive", true));
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.isExposed(), 5000);
    QCoreApplication::processEvents();

    TextDecoration match;
    match.offset = 4;
    match.length = 1;
    match.kind = DecorationKind::SearchMatch;
    session.decorationStore()->replace(
        DecorationSource::Search,
        session.document()->revision(),
        { match });
    session.lineWindowModelForTests()->refresh();

    QList<QQuickItem*> visualItems;
    QList<QQuickItem*> pendingItems;
    pendingItems.append(view);
    while (!pendingItems.isEmpty()) {
        QQuickItem* item = pendingItems.takeFirst();
        visualItems.append(item);
        pendingItems.append(item->childItems());
    }

    QQuickItem* selection = nullptr;
    QQuickItem* emptyLineNewlineSelection = nullptr;
    QQuickItem* search = nullptr;
    QQuickItem* textItem = nullptr;
    QStringList selectionDetails;
    for (QQuickItem* item : visualItems) {
        if (item->objectName()
                == QStringLiteral("selectionHighlight")) {
            selectionDetails.append(
                QStringLiteral("visible=%1 width=%2 height=%3")
                    .arg(item->isVisible())
                    .arg(item->width())
                    .arg(item->height()));
            if (item->isVisible() && item->width() > 0.0) {
                selection = item;
            }
        } else if (item->objectName()
                       == QStringLiteral(
                           "newlineSelectionHighlight")
                   && item->isVisible()
                   && item->parentItem()
                   && item->parentItem()->parentItem()
                   && item->parentItem()->parentItem()
                          ->property("plainText").toString()
                          .isEmpty()) {
            emptyLineNewlineSelection = item;
        } else if (item->objectName()
                       == QStringLiteral("searchHighlight")) {
            search = item;
        } else if (item->objectName()
                       == QStringLiteral("displayTextLine")
                   && item->property("text").toString()
                       == QStringLiteral("safasfasaf")) {
            textItem = item;
        }
    }
    QVERIFY2(selection, qPrintable(selectionDetails.join(
        QStringLiteral("; "))));
    QVERIFY(emptyLineNewlineSelection);
    QVERIFY(search);
    QVERIFY(textItem);
    QTRY_VERIFY_WITH_TIMEOUT(selection->isVisible(), 1000);
    QTRY_VERIFY_WITH_TIMEOUT(search->isVisible(), 1000);

    QCOMPARE(
        selection->height(),
        session.lineWindowModelForTests()->lineHeight());
    QCOMPARE(
        emptyLineNewlineSelection->height(),
        session.lineWindowModelForTests()->lineHeight());
    QCOMPARE(
        search->height(),
        session.lineWindowModelForTests()->lineHeight());
    QVERIFY(selection->width() > 0.0);
    QVERIFY(emptyLineNewlineSelection->width() > 0.0);
    QVERIFY(search->width() > 0.0);
    QVERIFY(search->width() < selection->width());
    const qreal textContentWidth =
        textItem->property("contentWidth").toReal();
    QVERIFY(selection->width() <= textContentWidth);
    QVERIFY2(textContentWidth - selection->width() <= 1.5,
        qPrintable(QStringLiteral("selection=%1 text=%2")
            .arg(selection->width())
            .arg(textContentWidth)));
    QCOMPARE(textItem->property("text").toString(),
             QStringLiteral("safasfasaf"));
    QVERIFY(!textItem->property("text").toString()
                 .contains(QStringLiteral("DOCTYPE")));
    window.hide();
}

void EditorCoreTests::oversizedSingleLineIsRejectedBeforePresentation()
{
    LoadedDocument loaded;
    loaded.filePath =
        QStringLiteral("oversized-single-line.nc");
    loaded.chunks.append(
        QString(
            EditorLimits::MaximumLineQChars + 1,
            QLatin1Char('G')));
    EditorSession session;
    QSignalSpy errorSpy(
        &session, &EditorSession::errorOccurred);
    QVERIFY(!session.initialize(std::move(loaded)));
    QCOMPARE(errorSpy.count(), 1);
    QCOMPARE(
        qvariant_cast<EditorErrorCode>(
            errorSpy.first().first()),
        EditorErrorCode::LineTooLong);
    QCOMPARE(session.document()->length(), 0);
}

void EditorCoreTests::maximumLineHorizontalScrollStaysBounded()
{
    EditorSession session;
    QVERIFY(session.initialize(makeDocument(
        QString(
            EditorLimits::MaximumLineQChars,
            QLatin1Char('X')))));

    const QString qmlPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    QQmlEngine engine;
    QQmlComponent component(
        &engine, QUrl::fromLocalFile(qmlPath));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QQuickItem* view =
        qobject_cast<QQuickItem*>(object.get());
    QVERIFY(view);
    QQuickWindow window;
    window.setGeometry(0, 0, 800, 180);
    view->setParentItem(window.contentItem());
    view->setSize(QSizeF(800.0, 180.0));
    QVERIFY(view->setProperty(
        "session",
        QVariant::fromValue(
            static_cast<QObject*>(&session))));
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.isExposed(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(
        object->property(
            "horizontalScrollSize").toReal() < 0.01,
        5000);

    QElapsedTimer timer;
    timer.start();
    QVERIFY(QMetaObject::invokeMethod(
        object.get(),
        "setHorizontalScrollPosition",
        Q_ARG(QVariant, QVariant(0.5))));
    QTRY_VERIFY_WITH_TIMEOUT(
        object->property(
            "horizontalScrollPosition").toReal() > 0.499,
        1000);
    QVERIFY(object->property(
        "horizontalScrollPosition").toReal() < 0.501);
    QVERIFY(QMetaObject::invokeMethod(
        object.get(),
        "setHorizontalScrollPosition",
        Q_ARG(QVariant, QVariant(1.0))));
    QTRY_VERIFY_WITH_TIMEOUT(
        object->property(
            "horizontalScrollPosition").toReal() > 0.999,
        1000);
    QVERIFY(QMetaObject::invokeMethod(
        object.get(),
        "scrollHorizontally",
        Q_ARG(QVariant, QVariant(1000000.0))));
    QVERIFY(object->property(
        "horizontalScrollPosition").toReal() > 0.999);
    verifyElapsedBelow("maximum-line horizontal scroll", timer.elapsed(), 100);
    window.hide();
}

void EditorCoreTests::horizontalScrollClampsWhenLongLineLeavesViewport()
{
    QString text = QStringLiteral("G54\n");
    const QString longLine(10000, QLatin1Char('X'));
    text.append(longLine);
    text.append(QLatin1Char('\n'));
    for (int line = 0; line < 20; ++line) {
        text.append(QStringLiteral("G54\n"));
    }
    EditorSession session;
    session.initialize(makeDocument(text));

    const QString qmlPath =
        QFINDTESTDATA("../qml/EditorLineView.qml");
    QQmlEngine engine;
    QQmlComponent component(
        &engine, QUrl::fromLocalFile(qmlPath));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QQuickItem* view =
        qobject_cast<QQuickItem*>(object.get());
    QVERIFY(view);
    QQuickWindow window;
    window.setGeometry(0, 0, 640, 30);
    view->setParentItem(window.contentItem());
    view->setSize(QSizeF(640.0, 30.0));
    QVERIFY(view->setProperty(
        "session",
        QVariant::fromValue(
            static_cast<QObject*>(&session))));
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.isExposed(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(
        object->property(
            "horizontalScrollSize").toReal() < 1.0,
        5000);
    QVERIFY(QMetaObject::invokeMethod(
        object.get(),
        "setHorizontalScrollPosition",
        Q_ARG(QVariant, QVariant(1.0))));
    QTRY_VERIFY_WITH_TIMEOUT(
        object->property(
            "horizontalScrollPosition").toReal() > 0.999,
        1000);

    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->resetViewport();
    model->scrollByPixels(
        10.0 * model->lineHeight());
    QTRY_VERIFY_WITH_TIMEOUT(
        model->windowStartLine() > 1,
        1000);
    QTRY_COMPARE_WITH_TIMEOUT(
        object->property(
            "horizontalScrollPosition").toReal(),
        0.0,
        3000);
    QTRY_COMPARE_WITH_TIMEOUT(
        object->property(
            "horizontalScrollSize").toReal(),
        1.0,
        3000);
    window.hide();
}

void EditorCoreTests::parserProducesNcTextDecorations()
{
    ParserService parser;
    const QVector<TextDecoration> decorations =
        parser.parseVisibleText(10, QStringLiteral("G54 X1 (HOME)"));

    QCOMPARE(decorations.size(), 3);
    QCOMPARE(decorations.at(0).offset, 10);
    QCOMPARE(decorations.at(0).length, 3);
    QCOMPARE(decorations.at(0).kind, DecorationKind::SyntaxCommand);
    QCOMPARE(decorations.at(1).offset, 14);
    QCOMPARE(decorations.at(1).length, 2);
    QCOMPARE(decorations.at(1).kind, DecorationKind::SyntaxAddress);
    QCOMPARE(decorations.at(2).offset, 17);
    QCOMPARE(decorations.at(2).length, 6);
    QCOMPARE(decorations.at(2).kind, DecorationKind::SyntaxComment);
}

void EditorCoreTests::lineWindowRefreshDoesNotPopulateSyntaxDecorations()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("G54 X1\nM30\n")));

    session.lineWindowModelForTests()
        ->setViewportMetrics(240.0, 30.0);
    QCOMPARE(session.decorationStore()->decorationCount(
                 DecorationSource::Syntax), 0);

    session.lineWindowModelForTests()->refresh();
    QCOMPARE(session.decorationStore()->decorationCount(
                 DecorationSource::Syntax), 0);
}

void EditorCoreTests::sessionKeepsSyntaxHighlightsDisabledWhileScrolling()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    EditorSession session;
    session.initialize(loaded);

    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->setViewportMetrics(768.0, 30.0);
    const int loadedLineCount = loadedDocumentLineCount(loaded);
    const int targetLines[] = { 0, loadedLineCount / 2, loadedLineCount - 50 };

    QElapsedTimer timer;
    timer.start();
    for (const int targetLine : targetLines) {
        model->resetViewport();
        model->scrollByPixels(
            targetLine * model->lineHeight());
        model->refresh();

        const int decorationCount =
            session.decorationStore()->decorationCount(
                DecorationSource::Syntax);
        QCOMPARE(decorationCount, 0);
    }
    verifyElapsedBelow("100MiB rendering with syntax highlighting disabled",
                       timer.elapsed(), 1000);
}

void EditorCoreTests::editingKeepsSyntaxHighlightsDisabled()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("G54 X1\nM30\n")));

    session.lineWindowModelForTests()
        ->setViewportMetrics(240.0, 30.0);
    session.lineWindowModelForTests()->refresh();
    const int cachedBeforeEdit =
        session.decorationStore()->decorationCount(
            DecorationSource::Syntax);
    QCOMPARE(cachedBeforeEdit, 0);

    session.insertText(QStringLiteral("N10 "));
    QCOMPARE(session.decorationStore()->decorationCount(
                 DecorationSource::Syntax), 0);

    session.lineWindowModelForTests()->refresh();
    QCOMPARE(session.decorationStore()->decorationCount(
                 DecorationSource::Syntax), 0);
    session.insertText(QStringLiteral("\n"));
    QCOMPARE(session.decorationStore()->decorationCount(
                 DecorationSource::Syntax), 0);

    session.undo();
    QCOMPARE(session.decorationStore()->decorationCount(
                 DecorationSource::Syntax), 0);
}

void EditorCoreTests::decorationSourcesRemainIndependent()
{
    TextDecorationStore store;
    TextDecoration syntax;
    syntax.offset = 10;
    syntax.length = 3;
    syntax.kind = DecorationKind::SyntaxCommand;
    TextDecoration search;
    search.offset = 11;
    search.length = 1;
    search.kind = DecorationKind::SearchMatch;

    store.replace(DecorationSource::Syntax, 4, { syntax });
    store.replace(DecorationSource::Search, 4, { search });
    QCOMPARE(store.decorationCount(DecorationSource::Syntax), 1);
    QCOMPARE(store.decorationCount(DecorationSource::Search), 1);

    store.clear(DecorationSource::Search);
    QCOMPARE(store.decorationCount(DecorationSource::Syntax), 1);
    QCOMPARE(store.decorationCount(DecorationSource::Search), 0);
    QCOMPARE(store.decorationsInRange(
                 DecorationSource::Syntax, 11, 12, 4).size(), 1);
}

void EditorCoreTests::staleDecorationRevisionIsRejected()
{
    TextDecorationStore store;
    TextDecoration decoration;
    decoration.offset = 5;
    decoration.length = 2;
    decoration.kind = DecorationKind::DiagnosticError;
    store.replace(DecorationSource::Diagnostics, 8, { decoration });

    QCOMPARE(store.decorationsInRange(
                 DecorationSource::Diagnostics, 0, 20, 7).size(), 0);
    QCOMPARE(store.decorationsInRange(
                 DecorationSource::Diagnostics, 0, 20, 8).size(), 1);
}

void EditorCoreTests::documentIONormalizesAndRestoresCrLfFile()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QByteArray original("G54\r\nG01 X1\r\nM30\r\n");
    const QString inputPath = tempDir.filePath(QStringLiteral("crlf-input.nc"));
    const QString outputPath = tempDir.filePath(QStringLiteral("crlf-output.nc"));
    QVERIFY(writeUtf8File(inputPath, original));

    const LoadResult loadResult = DocumentIO::loadFileSync(inputPath);
    QVERIFY2(loadResult.success,
             qPrintable(EditorErrorUtil::toText(loadResult.error)));
    QCOMPARE(loadResult.document.lineEnding, QStringLiteral("\r\n"));

    DocumentModel document;
    document.initialize(loadResult.document);
    QCOMPARE(document.allText(), QStringLiteral("G54\nG01 X1\nM30\n"));
    QCOMPARE(document.lineCount(), 4);

    TextSnapshot snapshot = document.createSnapshot();
    snapshot.filePath = outputPath;
    const SaveResult saveResult = DocumentIO::saveFileSync(snapshot);
    QVERIFY2(saveResult.success,
             qPrintable(EditorErrorUtil::toText(saveResult.error)));
    QVERIFY(filesEqual(inputPath, outputPath));
}

void EditorCoreTests::documentIORejectsRawFileAboveLimit()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString filePath = tempDir.filePath(QStringLiteral("too-large.nc"));
    QFile file(filePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.resize(EditorLimits::MaximumRawFileBytes + 1));
    file.close();

    const LoadResult result = DocumentIO::loadFileSync(filePath);

    QVERIFY(!result.success);
    QCOMPARE(result.error, EditorErrorCode::RawFileTooLarge);
}

void EditorCoreTests::documentIORejectsLineAboveConfiguredLimit()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString acceptedPath =
        tempDir.filePath(QStringLiteral("accepted-line.nc"));
    const QString rejectedPath =
        tempDir.filePath(QStringLiteral("rejected-line.nc"));
    QVERIFY(writeUtf8File(
        acceptedPath,
        QByteArray(EditorLimits::MaximumLineQChars, 'A')));
    QVERIFY(writeUtf8File(
        rejectedPath,
        QByteArray(EditorLimits::MaximumLineQChars + 1, 'A')));

    const LoadResult accepted =
        DocumentIO::loadFileSync(acceptedPath);
    QVERIFY2(accepted.success,
             qPrintable(EditorErrorUtil::toText(accepted.error)));

    const LoadResult rejected =
        DocumentIO::loadFileSync(rejectedPath);
    QVERIFY(!rejected.success);
    QCOMPARE(rejected.error, EditorErrorCode::LineTooLong);
}

void EditorCoreTests::documentRejectsInitialLineAboveLimitAcrossChunks()
{
    LoadedDocument loaded;
    loaded.displayName = QStringLiteral("chunked-long-line.nc");
    loaded.chunks.append(
        QString(EditorLimits::MaximumLineQChars / 2,
                QLatin1Char('A')));
    loaded.chunks.append(
        QString(EditorLimits::MaximumLineQChars
                    - loaded.chunks.first().length() + 1,
                QLatin1Char('B')));

    DocumentModel document;
    QCOMPARE(document.initialize(std::move(loaded)),
             EditorErrorCode::LineTooLong);
    QCOMPARE(document.length(), 0);
    QCOMPARE(document.lineCount(), 1);
}

void EditorCoreTests::documentRejectsEditThatCreatesLongLineAtomically()
{
    const QString firstLine(
        EditorLimits::MaximumLineQChars - 1,
        QLatin1Char('A'));
    DocumentModel document;
    QCOMPARE(
        document.initialize(
            makeDocument(firstLine + QStringLiteral("\nBB"))),
        EditorErrorCode::None);
    const QString before = document.allText();
    const int newlineOffset = firstLine.length();

    const EditResult result =
        applyDocumentEdit(document, newlineOffset, 1, QString());

    QVERIFY(!result.applied);
    QCOMPARE(result.error, EditorErrorCode::LineTooLong);
    QCOMPARE(document.allText(), before);
    QVERIFY(!document.canUndo());
    QVERIFY(!document.canRedo());
}

void EditorCoreTests::sessionRejectsEditAboveMaximumLineCount()
{
    LoadedDocument loaded;
    loaded.displayName = QStringLiteral("maximum-lines.nc");
    loaded.chunks.append(
        QString(EditorLimits::MaximumLineCount - 1, QLatin1Char('\n')));
    EditorSession session;
    session.initialize(std::move(loaded));
    QCOMPARE(session.document()->lineCount(), EditorLimits::MaximumLineCount);
    EditorLineWindowModel* model =
        session.lineWindowModelForTests();
    model->setViewportMetrics(300.0, 30.0);
    model->refresh();
    QCOMPARE(
        model->totalLineCount(),
        EditorLimits::MaximumLineCount);
    QVERIFY(model->rowCount()
            <= model->visibleLineCount() * 3 + 2);
    model->setVerticalScrollPosition(1.0);
    model->refresh();
    QCOMPARE(
        model->data(
            model->index(model->rowCount() - 1),
            EditorLineWindowModel::DocumentLineRole).toInt(),
        EditorLimits::MaximumLineCount - 1);
    QSignalSpy errorSpy(&session, &EditorSession::errorOccurred);

    session.insertText(QStringLiteral("\n"));

    QCOMPARE(session.document()->lineCount(), EditorLimits::MaximumLineCount);
    QCOMPARE(errorSpy.count(), 1);
    QVERIFY(!session.canUndo());
}

void EditorCoreTests::documentIOSavesUtf8SurrogatePairsAcrossEncodingBoundaries()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    constexpr uint codePoint = 0x1F642;
    const QChar high(QChar::highSurrogate(codePoint));
    const QChar low(QChar::lowSurrogate(codePoint));
    const QString emoji = QString::fromUcs4(&codePoint, 1);

    TextSnapshot windowSnapshot;
    windowSnapshot.filePath = tempDir.filePath(QStringLiteral("surrogate-window.nc"));
    windowSnapshot.lineEnding = QStringLiteral("\n");
    QString windowText(1024 * 1024 - 1, QLatin1Char('A'));
    windowText.append(high);
    windowText.append(low);
    windowText.append(QLatin1Char('\n'));
    windowSnapshot.content = PersistentRope::fromText(windowText).snapshot();

    SaveResult result = DocumentIO::saveFileSync(windowSnapshot);
    QVERIFY2(result.success,
             qPrintable(EditorErrorUtil::toText(result.error)));
    QFile windowFile(windowSnapshot.filePath);
    QVERIFY(windowFile.open(QIODevice::ReadOnly));
    const QByteArray windowBytes = windowFile.readAll();
    QCOMPARE(windowBytes.size(), 1024 * 1024 - 1 + emoji.toUtf8().size() + 1);
    QCOMPARE(windowBytes.mid(1024 * 1024 - 1, emoji.toUtf8().size()), emoji.toUtf8());
    QCOMPARE(windowBytes.right(1), QByteArrayLiteral("\n"));

    TextSnapshot spanSnapshot;
    spanSnapshot.filePath = tempDir.filePath(QStringLiteral("surrogate-spans.nc"));
    spanSnapshot.lineEnding = QStringLiteral("\r\n");
    QVector<QString> surrogateChunks;
    surrogateChunks.append(QString(8191, QLatin1Char('P')) + high);
    surrogateChunks.append(QString(low) + QStringLiteral("Q\n"));
    spanSnapshot.content =
        PersistentRope::fromChunks(std::move(surrogateChunks)).snapshot();

    result = DocumentIO::saveFileSync(spanSnapshot);
    QVERIFY2(result.success,
             qPrintable(EditorErrorUtil::toText(result.error)));
    QFile spanFile(spanSnapshot.filePath);
    QVERIFY(spanFile.open(QIODevice::ReadOnly));
    QCOMPARE(spanFile.readAll(), QByteArray(8191, 'P') + emoji.toUtf8()
                                  + QByteArrayLiteral("Q\r\n"));
}

void EditorCoreTests::documentIODetectsAndPreservesCommonEncodings()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    struct EncodingCase {
        QString name;
        QString text;
        QByteArray bytes;
    };
    QVector<EncodingCase> cases;

    EncodingCase utf8Bom;
    utf8Bom.name = QStringLiteral("UTF-8-BOM");
    utf8Bom.text = QStringLiteral("N10 (中文🙂)\r\nM30\r\n");
    utf8Bom.bytes = QByteArray("\xEF\xBB\xBF", 3) + utf8Bom.text.toUtf8();
    cases.append(utf8Bom);

    EncodingCase utf16Le;
    utf16Le.name = QStringLiteral("UTF-16LE");
    utf16Le.text = QStringLiteral("G54 (中文🙂)\r\nM30\r\n");
    QTextCodec* utf16Codec = QTextCodec::codecForName("UTF-16LE");
    QVERIFY(utf16Codec);
    std::unique_ptr<QTextEncoder> utf16Encoder(utf16Codec->makeEncoder(QTextCodec::IgnoreHeader));
    utf16Le.bytes = QByteArray("\xFF\xFE", 2) + utf16Encoder->fromUnicode(utf16Le.text);
    cases.append(utf16Le);

    EncodingCase gb18030;
    gb18030.name = QStringLiteral("GB18030");
    gb18030.text = QStringLiteral("N20 (中文程序)\r\nM30\r\n");
    QTextCodec* gbCodec = QTextCodec::codecForName("GB18030");
    QVERIFY(gbCodec);
    std::unique_ptr<QTextEncoder> gbEncoder(gbCodec->makeEncoder(QTextCodec::IgnoreHeader));
    gb18030.bytes = gbEncoder->fromUnicode(gb18030.text);
    cases.append(gb18030);

    for (int i = 0; i < cases.size(); ++i) {
        const EncodingCase& encodingCase = cases.at(i);
        const QString inputPath = tempDir.filePath(QStringLiteral("encoding-%1-input.nc").arg(i));
        const QString outputPath = tempDir.filePath(QStringLiteral("encoding-%1-output.nc").arg(i));
        QVERIFY(writeUtf8File(inputPath, encodingCase.bytes));

        const LoadResult loaded = DocumentIO::loadFileSync(inputPath);
        QVERIFY2(loaded.success,
                 qPrintable(EditorErrorUtil::toText(loaded.error)));
        QCOMPARE(loaded.document.encoding, encodingCase.name);
        QCOMPARE(loaded.document.lineEnding, QStringLiteral("\r\n"));

        DocumentModel document;
        document.initialize(loaded.document);
        QString normalized = encodingCase.text;
        normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        QCOMPARE(document.allText(), normalized);

        TextSnapshot snapshot = document.createSnapshot();
        snapshot.filePath = outputPath;
        const SaveResult saved = DocumentIO::saveFileSync(snapshot);
        QVERIFY2(saved.success,
                 qPrintable(EditorErrorUtil::toText(saved.error)));
        QVERIFY(filesEqual(inputPath, outputPath));
    }
}

void EditorCoreTests::documentIOLoadChunksRemainBoundedAcrossUtf8AndCrlf()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QByteArray row("N10 G01 X1 \xE4\xB8\xAD\r\n");
    const int rowCount = 240000;
    const QString inputPath = tempDir.filePath(QStringLiteral("utf8-crlf-chunks.nc"));
    QVERIFY(writeRepeatedUtf8Rows(inputPath, row, rowCount));

    const LoadResult result = DocumentIO::loadFileSync(inputPath);
    QVERIFY2(result.success,
             qPrintable(EditorErrorUtil::toText(result.error)));
    QCOMPARE(result.document.lineEnding, QStringLiteral("\r\n"));
    QCOMPARE(loadedDocumentLineCount(result.document), rowCount + 1);
    QVERIFY(result.document.chunks.size() > 1);

    int expectedOffset = 0;
    for (const QString& chunk : result.document.chunks) {
        QVERIFY(!chunk.isEmpty());
        QVERIFY(chunk.length() < 2 * 1024 * 1024);
        QVERIFY(!chunk.contains(QLatin1Char('\r')));
        expectedOffset += chunk.length();
    }
    QString normalizedRow = QString::fromUtf8(row);
    normalizedRow.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    QCOMPARE(expectedOffset, normalizedRow.length() * rowCount);
}

void EditorCoreTests::documentIOLoadsEditsAndSaves100MiBLfFileInChunks()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QByteArray row("G01 X123.456 Y789.012 Z-3.210 F1000\n");
    const int targetBytes = 40 * 1024 * 1024;
    const int rowCount = targetBytes / row.size();
    const int expectedLength = rowCount * row.size();

    const QString inputPath = tempDir.filePath(QStringLiteral("large-input.nc"));
    const QString outputPath = tempDir.filePath(QStringLiteral("large-output.nc"));
    QVERIFY(writeRepeatedUtf8Rows(inputPath, row, rowCount));

    QElapsedTimer timer;
    timer.start();
    const LoadResult loadResult = DocumentIO::loadFileSync(inputPath);
    verifyElapsedBelow("100MiB file sync load", timer.elapsed(), 30000);

    QVERIFY2(loadResult.success,
             qPrintable(EditorErrorUtil::toText(loadResult.error)));
    QVERIFY(loadResult.document.chunks.size() > 1);
    QCOMPARE(loadResult.document.lineEnding, QStringLiteral("\n"));
    QCOMPARE(loadedDocumentLineCount(loadResult.document), rowCount + 1);

    timer.restart();
    TestEditorSession session;
    session.initialize(loadResult.document);
    verifyElapsedBelow("100MiB session initialize", timer.elapsed(), 5000);

    QCOMPARE(session.document()->length(), expectedLength);
    QCOMPARE(session.document()->lineCount(), rowCount + 1);
    QCOMPARE(session.document()->lineStartOffset(1), row.size());

    EditorLineWindowModel* lineModel =
        session.lineWindowModelForTests();
    lineModel->setViewportMetrics(768.0, 30.0);
    lineModel->scrollByPixels(
        (session.document()->lineCount() / 2)
        * lineModel->lineHeight());

    timer.restart();
    lineModel->refresh();
    verifyElapsedBelow(
        "100MiB visible line-window refresh",
        timer.elapsed(),
        250);
    QVERIFY(
        lineModel->rowCount()
        <= lineModel->visibleLineCount() * 3 + 2);

    timer.restart();
    session.findText(QStringLiteral("G01"));
    verifyElapsedBelow("100MiB limited search", timer.elapsed(), 1000);
    QVERIFY(session.searchState()->totalMatchCount() > 1000);
    QCOMPARE(session.searchState()->cachedMatchCount(), 1000);
    QVERIFY(!session.searchState()->hasCompleteMatchSet());

    session.clearSelection();
    session.cursor()->selectRange(0, 0);
    timer.restart();
    session.insertText(QStringLiteral("N10 "));
    verifyElapsedBelow("100MiB front insert", timer.elapsed(), 1000);
    QCOMPARE(session.document()->length(), expectedLength + 4);

    timer.restart();
    session.undo();
    verifyElapsedBelow("100MiB undo front insert", timer.elapsed(), 1000);
    QCOMPARE(session.document()->length(), expectedLength);

    TextSnapshot snapshot = session.createSaveSnapshot();
    snapshot.filePath = outputPath;

    timer.restart();
    const SaveResult saveResult = DocumentIO::saveFileSync(snapshot);
    verifyElapsedBelow("100MiB file sync save", timer.elapsed(), 30000);
    QVERIFY2(saveResult.success,
             qPrintable(EditorErrorUtil::toText(saveResult.error)));

    QVERIFY(filesEqual(inputPath, outputPath));
}

void EditorCoreTests::documentIOCancels100MiBAsyncLoadWithProgress()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QByteArray row("G01 X123.456 Y789.012 Z-3.210 F1000\n");
    const int targetBytes = 40 * 1024 * 1024;
    const int rowCount = targetBytes / row.size();
    const QString filePath = tempDir.filePath(QStringLiteral("cancel-load-100MiB.nc"));
    QVERIFY(writeRepeatedUtf8Rows(filePath, row, rowCount));

    WorkspaceTaskManager tasks;
    bool finished = false;
    LoadResult finalResult;
    qreal highestProgress = 0.0;
    connect(&tasks, &WorkspaceTaskManager::taskProgress, this,
            [&highestProgress](int, qreal progress) {
        highestProgress = std::max(highestProgress, progress);
    });

    const int taskId = tasks.submit<LoadResult>(
        WorkspaceTaskType::Load,
        this,
        [filePath](TaskContext& context) {
            return DocumentIO::loadFile(filePath, &context);
        },
        [&finished, &finalResult](const LoadResult& result) {
            finalResult = result;
            finished = true;
        });
    QVERIFY(taskId > 0);
    QTRY_VERIFY_WITH_TIMEOUT(highestProgress > 0.0, 5000);
    tasks.cancel(taskId);
    QTRY_VERIFY_WITH_TIMEOUT(finished, 5000);
    QVERIFY(finalResult.canceled);
    QVERIFY(!finalResult.success);
    QCOMPARE(finalResult.document.filePath, filePath);
}

void EditorCoreTests::documentIOCancels100MiBAsyncSaveWithoutReplacingTarget()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString filePath = tempDir.filePath(QStringLiteral("cancel-save-100MiB.nc"));
    const QByteArray originalBytes("ORIGINAL-TARGET-CONTENT\n");
    QVERIFY(writeUtf8File(filePath, originalBytes));

    DocumentModel document;
    document.initialize(makeLargeChunkedDocument());
    TextSnapshot snapshot = document.createSnapshot();
    snapshot.filePath = filePath;

    WorkspaceTaskManager tasks;
    bool finished = false;
    SaveResult finalResult;

    const int taskId = tasks.submit<SaveResult>(
        WorkspaceTaskType::Save,
        this,
        [snapshot](TaskContext& context) {
            return DocumentIO::saveFile(snapshot, &context);
        },
        [&finished, &finalResult](const SaveResult& result) {
            finalResult = result;
            finished = true;
        });
    QVERIFY(taskId > 0);
    tasks.cancel(taskId);
    QTRY_VERIFY_WITH_TIMEOUT(finished, 5000);
    QVERIFY(finalResult.canceled);
    QVERIFY(!finalResult.success);
    QCOMPARE(finalResult.filePath, filePath);
    QCOMPARE(finalResult.error, EditorErrorCode::None);

    QFile file(filePath);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), originalBytes);
}

void EditorCoreTests::markSavedIgnoresStaleAndFutureRevisions()
{
    DocumentModel document;
    document.initialize(makeDocument(QStringLiteral("G54\nM30\n")));

    QCOMPARE(document.revision(), 0);
    QCOMPARE(document.savedRevision(), 0);
    QVERIFY(!document.isDirty());

    QVERIFY(applyDocumentEdit(
        document, 0, 0, QStringLiteral("A")).applied);
    QVERIFY(applyDocumentEdit(
        document, document.length(), 0, QStringLiteral("B")).applied);

    QCOMPARE(document.revision(), 2);
    QVERIFY(document.isDirty());

    document.markSaved(2);
    QCOMPARE(document.savedRevision(), 2);
    QVERIFY(!document.isDirty());

    document.markSaved(1);
    QCOMPARE(document.savedRevision(), 2);
    QVERIFY(!document.isDirty());

    QVERIFY(applyDocumentEdit(
        document, document.length(), 0, QStringLiteral("C")).applied);
    QCOMPARE(document.revision(), 3);
    QCOMPARE(document.savedRevision(), 2);
    QVERIFY(document.isDirty());

    document.markSaved(2);
    QCOMPARE(document.savedRevision(), 2);
    QVERIFY(document.isDirty());

    document.markSaved(4);
    QCOMPARE(document.savedRevision(), 2);
    QVERIFY(document.isDirty());
}

void EditorCoreTests::multiReplaceUndoRestoresDifferentLengthText()
{
    const QString original = QStringLiteral("A G54 B G54 C\n");
    EditorSession session;
    session.initialize(makeDocument(original));

    QVector<QPair<int, int>> ranges;
    ranges.append(qMakePair(2, 3));
    ranges.append(qMakePair(8, 3));

    session.replaceRanges(ranges, QStringLiteral("LONG"));
    QCOMPARE(session.document()->allText(), QStringLiteral("A LONG B LONG C\n"));

    session.undo();
    QCOMPARE(session.document()->allText(), original);

    session.redo();
    QCOMPARE(session.document()->allText(), QStringLiteral("A LONG B LONG C\n"));
}

void EditorCoreTests::multiReplaceUndoRestoresDeletedText()
{
    const QString original = QStringLiteral("aaXbbXcc");
    EditorSession session;
    session.initialize(makeDocument(original));

    QVector<QPair<int, int>> ranges;
    ranges.append(qMakePair(2, 1));
    ranges.append(qMakePair(5, 1));

    session.replaceRanges(ranges, QString());
    QCOMPARE(session.document()->allText(), QStringLiteral("aabbcc"));

    session.undo();
    QCOMPARE(session.document()->allText(), original);

    session.redo();
    QCOMPARE(session.document()->allText(), QStringLiteral("aabbcc"));
}

void EditorCoreTests::batchReplaceKeepsRopeLineMetadataCorrect()
{
    QString original;
    QVector<QPair<int, int>> ranges;
    original.reserve(64 * 1024);

    for (int line = 0; line < 4000; ++line) {
        const int lineStart = original.length();
        const QString row = QStringLiteral("N%1 X G54 M30\n").arg(line, 4, 10, QLatin1Char('0'));
        const int markerColumn = row.indexOf(QLatin1Char('X'));
        if (line % 80 == 0) {
            ranges.append(qMakePair(lineStart + markerColumn, 1));
        }
        original.append(row);
    }

    EditorSession session;
    session.initialize(makeDocument(original));
    QCOMPARE(session.document()->lineCount(), expectedLineCount(original));

    session.replaceRanges(ranges, QStringLiteral("A\nB"));
    const QString replaced = session.document()->allText();
    QCOMPARE(session.document()->lineCount(), expectedLineCount(replaced));
    QCOMPARE(session.document()->lineText(1), QStringLiteral("B G54 M30"));

    session.undo();
    QCOMPARE(session.document()->allText(), original);
    QCOMPARE(session.document()->lineCount(), expectedLineCount(original));

    session.redo();
    QCOMPARE(session.document()->allText(), replaced);
    QCOMPARE(session.document()->lineCount(), expectedLineCount(replaced));
}

void EditorCoreTests::batchReplace1000MatchesIn100MiBStaysBoundedAndUndoable()
{
    EditorSession session;
    session.initialize(makeLargeChunkedDocument());
    const int originalLength = session.document()->length();
    const int originalLineCount = session.document()->lineCount();

    QVector<QPair<int, int>> ranges;
    ranges.reserve(1000);
    for (int i = 0; i < 1000; ++i) {
        ranges.append(qMakePair(i * 80 + 10, 1));
    }

    QElapsedTimer timer;
    timer.start();
    session.replaceRanges(ranges, QStringLiteral("XYZ"));
    verifyElapsedBelow("100MiB 1000-match replace", timer.elapsed(), 1000);
    QCOMPARE(session.document()->length(), originalLength + 2000);
    QCOMPARE(session.document()->lineCount(), originalLineCount);
    QCOMPARE(session.document()->text(10, 3), QStringLiteral("XYZ"));
    QCOMPARE(session.document()->text(92, 3), QStringLiteral("XYZ"));

    timer.restart();
    session.undo();
    verifyElapsedBelow("100MiB 1000-match replace undo", timer.elapsed(), 1000);
    QCOMPARE(session.document()->length(), originalLength);
    QCOMPARE(session.document()->lineCount(), originalLineCount);
    QCOMPARE(session.document()->text(10, 1), QStringLiteral("G"));

    timer.restart();
    session.redo();
    verifyElapsedBelow("100MiB 1000-match replace redo", timer.elapsed(), 1000);
    QCOMPARE(session.document()->length(), originalLength + 2000);
    QCOMPARE(session.document()->lineCount(), originalLineCount);
    QCOMPARE(session.document()->text(10, 3), QStringLiteral("XYZ"));
}

void EditorCoreTests::batchReplace1000MultilineMatchesIn100MiBStaysBoundedAndUndoable()
{
    EditorSession session;
    session.initialize(makeLargeChunkedDocument());
    const int originalLength = session.document()->length();
    const int originalLineCount = session.document()->lineCount();

    QVector<QPair<int, int>> ranges;
    ranges.reserve(1000);
    for (int i = 0; i < 1000; ++i) {
        ranges.append(qMakePair(i * 80 + 10, 1));
    }

    QElapsedTimer timer;
    timer.start();
    session.replaceRanges(ranges, QStringLiteral("A\nB"));
    verifyElapsedBelow("100MiB 1000-match multiline replace", timer.elapsed(), 1000);
    QCOMPARE(session.document()->length(), originalLength + 2000);
    QCOMPARE(session.document()->lineCount(), originalLineCount + 1000);
    QCOMPARE(session.document()->text(10, 3), QStringLiteral("A\nB"));
    QCOMPARE(session.document()->lineStartOffset(1), 12);
    QCOMPARE(session.document()->lineStartOffset(2), 82);
    QCOMPARE(session.document()->lineStartOffset(2000), 82000);

    timer.restart();
    session.undo();
    verifyElapsedBelow("100MiB 1000-match multiline undo", timer.elapsed(), 1000);
    QCOMPARE(session.document()->length(), originalLength);
    QCOMPARE(session.document()->lineCount(), originalLineCount);
    QCOMPARE(session.document()->lineStartOffset(1), 80);
    QCOMPARE(session.document()->lineStartOffset(1000), 80000);
    QCOMPARE(session.document()->text(10, 1), QStringLiteral("G"));

    timer.restart();
    session.redo();
    verifyElapsedBelow("100MiB 1000-match multiline redo", timer.elapsed(), 1000);
    QCOMPARE(session.document()->length(), originalLength + 2000);
    QCOMPARE(session.document()->lineCount(), originalLineCount + 1000);
    QCOMPARE(session.document()->text(10, 3), QStringLiteral("A\nB"));
    QCOMPARE(session.document()->lineStartOffset(2000), 82000);
}

void EditorCoreTests::searchFindsMatchAcrossInternalScanWindowBoundary()
{
    const int windowLength = 256 * 1024;
    QString text =
        makeBoundedLinesText(windowLength - 1);
    text.append(QStringLiteral("ABC\nM30\n"));

    TestEditorSession session;
    session.initialize(makeDocument(text));
    session.findText(QStringLiteral("ABC"));

    QCOMPARE(session.searchState()->totalMatchCount(), 1);
    QCOMPARE(session.searchState()->totalMatchCount(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, windowLength - 1);
    QCOMPARE(session.searchState()->currentMatch().length, 3);
}

void EditorCoreTests::asyncSearchAppliesOnlyLatestQueryResult()
{
    QString text;
    text.reserve(16 * 1024 * 1024 + 64);
    text.append(QStringLiteral("TARGET\n"));
    const QString row(80, QLatin1Char('G'));
    while (text.length() < 16 * 1024 * 1024) {
        text.append(row);
        text.append(QLatin1Char('\n'));
    }

    WorkspaceTaskManager async;
    TestEditorSession session(&async);
    session.initialize(makeDocument(text));

    session.findText(QStringLiteral("UNMATCHED_LONG_PATTERN"));
    QVERIFY(session.isLoading());
    session.findText(QStringLiteral("TARGET"));

    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QCOMPARE(session.searchState()->totalMatchCount(), 1);
    QCOMPARE(session.searchState()->totalMatchCount(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 0);
    QCOMPARE(session.searchSummary(), QStringLiteral("1/1"));
}

void EditorCoreTests::rapid100MiBSearchesCancelStaleWorkAndApplyLatestResult()
{
    WorkspaceTaskManager async;
    TestEditorSession session(&async);
    session.initialize(makeLargeChunkedDocument());

    for (int i = 0; i < 24; ++i) {
        session.findText(QStringLiteral("UNMATCHED_PATTERN_%1").arg(i));
    }
    session.findText(QStringLiteral("GGGG"));

    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QVERIFY(session.searchState()->totalMatchCount() > 1000);
    QCOMPARE(session.searchState()->cachedMatchCount(), 1000);
    QVERIFY(!session.searchState()->hasCompleteMatchSet());
    QCOMPARE(session.searchState()->currentMatch().offset, 1);
    QCOMPARE(async.activeTaskCount(), 0);
    QCOMPARE(async.peakTaskCount(), 1);
}

void EditorCoreTests::oversizedSearchQueryIsRejectedBeforeStarting100MiBTask()
{
    WorkspaceTaskManager async;
    TestEditorSession session(&async);
    session.initialize(makeLargeChunkedDocument());

    const QString oversized(EditorLimits::MaximumSearchQueryLength + 1, QLatin1Char('G'));
    QElapsedTimer timer;
    timer.start();
    session.findText(oversized);
    verifyElapsedBelow("oversized query rejection", timer.elapsed(), 100);

    QVERIFY(!session.isLoading());
    QCOMPARE(session.searchState()->totalMatchCount(), 0);
    QCOMPARE(async.activeTaskCount(), 0);
    QCOMPARE(async.peakTaskCount(), 0);
    QVERIFY(session.searchSummary().contains(QString::number(EditorLimits::MaximumSearchQueryLength)));

    session.findText(QStringLiteral("GGGG"));
    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QVERIFY(session.searchState()->totalMatchCount() > 1000);
    QCOMPARE(session.searchState()->cachedMatchCount(), 1000);
    QCOMPARE(async.activeTaskCount(), 0);
    QCOMPARE(async.peakTaskCount(), 1);
}

void EditorCoreTests::maximumLengthSearchQueryMatchesAcrossStorageBoundary()
{
    QString query = makeBoundedLinesText(
        EditorLimits::MaximumSearchQueryLength);
    query[query.length() - 2] = QLatin1Char('B');
    const int split = query.length() / 2;

    QVector<QString> chunks;
    chunks.append(QStringLiteral("PREFIX") + query.left(split));
    chunks.append(query.mid(split) + QStringLiteral("SUFFIX"));

    TestEditorSession session;
    session.initialize(makeChunkedDocument(chunks));
    session.findText(query);

    QCOMPARE(session.searchState()->totalMatchCount(), 1);
    QCOMPARE(session.searchState()->totalMatchCount(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 6);
    QCOMPARE(session.searchState()->currentMatch().length, EditorLimits::MaximumSearchQueryLength);
}

void EditorCoreTests::longSearchQueryAcrossThousandsOf100MiBFragmentsStaysBounded()
{
    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("fragmented-long-query-100MiB.nc");
    const QString chunk(1024 * 1024, QLatin1Char('G'));
    for (int i = 0; i < 40; ++i) {
        loaded.chunks.append(chunk);
    }

    TestEditorSession session;
    session.initialize(loaded);
    constexpr int queryLength = 8192;
    session.replaceRange(0, 1, QStringLiteral("X"));
    for (int i = 1; i < queryLength; ++i) {
        session.replaceRange(i, 1, QStringLiteral("A"));
    }
    QCOMPARE(session.document()->text(0, queryLength),
             QStringLiteral("X") + QString(queryLength - 1, QLatin1Char('A')));

    QString query(queryLength, QLatin1Char('A'));
    query[0] = QLatin1Char('X');
    QElapsedTimer timer;
    timer.start();
    session.findText(query);
    verifyElapsedBelow("100MiB fragmented long-query search", timer.elapsed(), 5000);

    QCOMPARE(session.searchState()->totalMatchCount(), 1);
    QCOMPARE(session.searchState()->totalMatchCount(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 0);
    QCOMPARE(session.searchState()->currentMatch().length, queryLength);
}

void EditorCoreTests::repeatedSearchesReuseSnapshotWithoutStaleResults()
{
    TestEditorSession session;
    session.initialize(makeDocument(QStringLiteral("G54\nM30\n")));

    session.findText(QStringLiteral("G54"));
    QCOMPARE(session.searchState()->totalMatchCount(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 0);

    session.findText(QStringLiteral("M30"));
    QCOMPARE(session.searchState()->totalMatchCount(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 4);

    session.insertText(QStringLiteral("G54\n"));
    session.findText(QStringLiteral("G54"));
    QCOMPARE(session.searchState()->totalMatchCount(), 2);
}

void EditorCoreTests::searchResultsInvalidateAndRefreshAfterDocumentEdit()
{
    WorkspaceTaskManager async;
    TestEditorSession session(&async);
    session.initialize(makeDocument(QStringLiteral("G54\nM30\n")));

    session.findText(QStringLiteral("G54"));
    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QCOMPARE(session.searchState()->totalMatchCount(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 0);

    session.cursor()->selectRange(0, 0);
    session.insertText(QStringLiteral("N"));
    QCOMPARE(session.searchState()->totalMatchCount(), 0);
    QVERIFY(session.searchState()->isSearching());

    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QCOMPARE(session.searchState()->totalMatchCount(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 1);
    QCOMPARE(async.submittedTaskCount(), 2);
}

void EditorCoreTests::rapid100MiBEditsDebounceSearchRefreshIntoOneTask()
{
    WorkspaceTaskManager async;
    TestEditorSession session(&async);
    session.initialize(makeLargeChunkedDocument());

    session.findText(QStringLiteral("GGGG"));
    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    const int initialMatchCount =
        session.searchState()->totalMatchCount();
    QVERIFY(initialMatchCount > 1000);
    QCOMPARE(session.searchState()->cachedMatchCount(), 1000);
    QCOMPARE(async.submittedTaskCount(), 1);

    session.cursor()->selectRange(0, 0);
    for (int i = 0; i < 50; ++i) {
        session.insertText(QStringLiteral("X"));
    }
    QCOMPARE(session.searchState()->totalMatchCount(), 0);
    QCOMPARE(async.activeTaskCount(), 0);
    QTest::qWait(100);
    QCOMPARE(async.submittedTaskCount(), 1);

    QTest::qWait(120);
    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QCOMPARE(session.searchState()->totalMatchCount(), initialMatchCount);
    QCOMPARE(session.searchState()->currentMatch().offset, 51);
    QCOMPARE(async.submittedTaskCount(), 2);
    QCOMPARE(async.peakTaskCount(), 1);
}

void EditorCoreTests::closingSearchStops100MiBRefreshAfterLaterEdits()
{
    WorkspaceTaskManager async;
    TestEditorSession session(&async);
    session.initialize(makeLargeChunkedDocument());

    session.findText(QStringLiteral("GGGG"));
    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QVERIFY(session.searchState()->totalMatchCount() > 1000);
    QCOMPARE(session.searchState()->cachedMatchCount(), 1000);
    QCOMPARE(async.submittedTaskCount(), 1);

    session.endSearch();
    QCOMPARE(session.searchState()->totalMatchCount(), 0);
    QVERIFY(!session.isLoading());

    session.cursor()->selectRange(0, 0);
    for (int i = 0; i < 50; ++i) {
        session.insertText(QStringLiteral("X"));
    }
    QTest::qWait(250);

    QCOMPARE(async.submittedTaskCount(), 1);
    QCOMPARE(async.activeTaskCount(), 0);
    QCOMPARE(session.searchState()->totalMatchCount(), 0);
}

void EditorCoreTests::closingSearchCancelsRunning100MiBTask()
{
    WorkspaceTaskManager async;
    TestEditorSession session(&async);
    session.initialize(makeLargeChunkedDocument());

    const QString absentQuery(32 * 1024, QLatin1Char('Z'));
    session.findText(absentQuery);
    QCOMPARE(async.submittedTaskCount(), 1);
    QCOMPARE(async.activeTaskCount(), 1);

    session.endSearch();
    QVERIFY(!session.isLoading());
    QCOMPARE(session.searchState()->totalMatchCount(), 0);

    QTRY_COMPARE_WITH_TIMEOUT(async.activeTaskCount(), 0, 5000);
    QCOMPARE(session.searchState()->totalMatchCount(), 0);
    QCOMPARE(async.submittedTaskCount(), 1);
}

void EditorCoreTests::currentFindTargetDestructionCancelsRunningTask()
{
    WorkspaceTaskManager tasks;
    CurrentFindSession findSession(&tasks);
    EditorSession* session = new EditorSession;
    QVERIFY(session->initialize(makeLargeChunkedDocument()));
    QVERIFY(findSession.bindTarget(session->findTargetForTests()));
    QSignalSpy closeSpy(
        &findSession,
        &CurrentFindSession::closeRequested);

    findSession.findText(QStringLiteral("ABSENT_SEARCH_TARGET"));
    QVERIFY(findSession.isLoading());
    delete session;

    QVERIFY(!findSession.isActive());
    QVERIFY(!findSession.isLoading());
    QCOMPARE(findSession.searchResultCount(), 0);
    QCOMPARE(closeSpy.count(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(!tasks.isBusy(), 5000);
    QCOMPARE(findSession.searchResultCount(), 0);
}

void EditorCoreTests::currentFindTargetRebindIgnoresOldDocumentChanges()
{
    EditorSession first;
    EditorSession second;
    QVERIFY(first.initialize(makeDocument(QStringLiteral("G54\n"))));
    QVERIFY(second.initialize(makeDocument(QStringLiteral("M30\n"))));
    CurrentFindSession findSession(nullptr);

    QVERIFY(findSession.bindTarget(first.findTargetForTests()));
    findSession.findText(QStringLiteral("G54"));
    QCOMPARE(findSession.searchResultCount(), 1);

    QVERIFY(findSession.bindTarget(second.findTargetForTests()));
    QCOMPARE(findSession.searchResultCount(), 0);
    QVERIFY(findSession.query().isEmpty());
    findSession.findText(QStringLiteral("M30"));
    QCOMPARE(findSession.searchResultCount(), 1);
    const int secondRevision = findSession.revision();

    first.cursor()->setPosition(0);
    first.insertText(QStringLiteral("N"));
    QCOMPARE(findSession.searchResultCount(), 1);
    QCOMPARE(findSession.revision(), secondRevision);
    QCOMPARE(findSession.currentMatch().offset, 0);
}

void EditorCoreTests::searchStopsAtStoredMatchLimitAndDisablesReplaceAll()
{
    QString text;
    text.reserve(3 * 1024);
    for (int i = 0; i < 1200; ++i) {
        text.append(QStringLiteral("G "));
    }

    TestEditorSession session;
    session.initialize(makeDocument(text));
    session.cursor()->setPosition(0);
    session.findText(QStringLiteral("G"));

    QCOMPARE(session.searchState()->totalMatchCount(), 1200);
    QCOMPARE(session.searchState()->cachedMatchCount(), 1000);
    QCOMPARE(session.searchState()->currentOrdinal(), 0);
    QVERIFY(!session.searchState()->hasCompleteMatchSet());
    QCOMPARE(session.searchSummary(), QStringLiteral("1/1200"));

    session.replaceAll(QStringLiteral("G"), QStringLiteral("X"));
    QCOMPARE(session.document()->allText(), text);
}

void EditorCoreTests::searchCentersBoundedWindowAroundCursorAndReportsGlobalOrdinal()
{
    QString text;
    text.reserve(5 * 1024);
    for (int i = 0; i < 2500; ++i) {
        text.append(QStringLiteral("G "));
    }

    TestEditorSession session;
    session.initialize(makeDocument(text));
    session.cursor()->setPosition(3000);
    session.findText(QStringLiteral("G"));

    QCOMPARE(session.searchState()->totalMatchCount(), 2500);
    QCOMPARE(session.searchState()->cachedMatchCount(), 1000);
    QCOMPARE(session.searchState()->cacheFirstOrdinal(), 1000);
    QCOMPARE(session.searchState()->cachedIndex(), 500);
    QCOMPARE(session.searchState()->currentOrdinal(), 1500);
    QCOMPARE(session.searchState()->currentMatch().offset, 3000);
    QCOMPARE(session.searchSummary(), QStringLiteral("1501/2500"));
    QVERIFY(!session.searchState()->hasCompleteMatchSet());
}

void EditorCoreTests::limitedSearchFindNextAndReplaceContinuePastStoredMatches()
{
    QString text;
    text.reserve(3 * 1024);
    for (int i = 0; i < 1200; ++i) {
        text.append(QStringLiteral("G "));
    }

    TestEditorSession session;
    session.initialize(makeDocument(text));
    session.findText(QStringLiteral("G"));

    QCOMPARE(session.searchState()->totalMatchCount(), 1200);
    QCOMPARE(session.searchState()->cachedMatchCount(), 1000);
    QVERIFY(!session.searchState()->hasCompleteMatchSet());
    session.searchState()->setCurrentCachedIndex(999);
    QCOMPARE(session.searchState()->currentMatch().offset, 1998);
    QCOMPARE(session.searchState()->currentOrdinal(), 999);

    session.findNext();
    QCOMPARE(session.searchState()->cacheFirstOrdinal(), 1000);
    QCOMPARE(session.searchState()->cachedIndex(), 0);
    QCOMPARE(session.searchState()->currentOrdinal(), 1000);
    QCOMPARE(session.searchState()->currentMatch().offset, 2000);
    QCOMPARE(session.searchSummary(), QStringLiteral("1001/1200"));
    QVERIFY(!session.searchState()->hasCompleteMatchSet());

    session.findPrevious();
    QCOMPARE(session.searchState()->cacheFirstOrdinal(), 0);
    QCOMPARE(session.searchState()->cachedIndex(), 999);
    QCOMPARE(session.searchState()->currentOrdinal(), 999);
    QCOMPARE(session.searchState()->currentMatch().offset, 1998);

    session.findPrevious();
    QCOMPARE(session.searchState()->cachedIndex(), 998);
    QCOMPARE(session.searchState()->currentMatch().offset, 1996);
    session.findNext();
    QCOMPARE(session.searchState()->currentMatch().offset, 1998);
    session.findNext();
    QCOMPARE(session.searchState()->cachedIndex(), 0);
    QCOMPARE(session.searchState()->currentOrdinal(), 1000);
    QCOMPARE(session.searchState()->currentMatch().offset, 2000);

    session.replaceCurrent(QStringLiteral("G"), QStringLiteral("X"));
    QCOMPARE(session.document()->text(2000, 1), QStringLiteral("X"));
    QCOMPARE(session.searchState()->totalMatchCount(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(
        session.searchState()->totalMatchCount(),
        1199,
        5000);
    QCOMPARE(session.searchState()->currentOrdinal(), 1000);
    QCOMPARE(session.searchState()->currentMatch().offset, 2002);
    QVERIFY(!session.searchState()->hasCompleteMatchSet());
}

void EditorCoreTests::limitedSearchCanPageBackwardAcrossMultipleBatches()
{
    QString text;
    text.reserve(7 * 1024);
    for (int i = 0; i < 3200; ++i) {
        text.append(QStringLiteral("G "));
    }

    TestEditorSession session;
    session.initialize(makeDocument(text));
    session.findText(QStringLiteral("G"));

    QCOMPARE(session.searchState()->totalMatchCount(), 3200);
    session.searchState()->setCurrentCachedIndex(999);
    session.findNext();
    QCOMPARE(session.searchState()->cacheFirstOrdinal(), 1000);
    QCOMPARE(session.searchState()->currentOrdinal(), 1000);
    QCOMPARE(session.searchState()->currentMatch().offset, 2000);

    session.searchState()->setCurrentCachedIndex(999);
    QCOMPARE(session.searchState()->currentOrdinal(), 1999);
    QCOMPARE(session.searchState()->currentMatch().offset, 3998);
    session.findNext();
    QCOMPARE(session.searchState()->cacheFirstOrdinal(), 2000);
    QCOMPARE(session.searchState()->currentOrdinal(), 2000);
    QCOMPARE(session.searchState()->currentMatch().offset, 4000);

    session.findPrevious();
    QCOMPARE(session.searchState()->cacheFirstOrdinal(), 1000);
    QCOMPARE(session.searchState()->currentOrdinal(), 1999);
    QCOMPARE(session.searchState()->currentMatch().offset, 3998);
    session.findNext();
    QCOMPARE(session.searchState()->currentOrdinal(), 2000);
    QCOMPARE(session.searchState()->currentMatch().offset, 4000);

    session.cursor()->setPosition(0);
    session.findText(QStringLiteral("G"));
    QCOMPARE(session.searchState()->cacheFirstOrdinal(), 0);
    session.searchState()->setCurrentCachedIndex(0);
    session.findPrevious();
    QCOMPARE(session.searchState()->cacheFirstOrdinal(), 2200);
    QCOMPARE(session.searchState()->currentOrdinal(), 3199);
    QCOMPARE(session.searchState()->currentMatch().offset, 6398);
    QCOMPARE(session.searchSummary(), QStringLiteral("3200/3200"));
    QVERIFY(!session.searchState()->hasCompleteMatchSet());

    session.findNext();
    QCOMPARE(session.searchState()->cacheFirstOrdinal(), 0);
    QCOMPARE(session.searchState()->currentOrdinal(), 0);
    QCOMPARE(session.searchState()->currentMatch().offset, 0);
    QCOMPARE(session.searchSummary(), QStringLiteral("1/3200"));
}

void EditorCoreTests::singleReplaceUpdatesComplete100MiBResultsWithoutRescan()
{
    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("single-replace-incremental-100MiB.nc");
    loaded.chunks.reserve(40);
    QString chunk = makeBoundedLinesText(
        1024 * 1024);
    chunk.replace(32, 6, QStringLiteral("NEEDLE"));
    for (int i = 0; i < 40; ++i) {
        loaded.chunks.append(chunk);
    }

    WorkspaceTaskManager async;
    TestEditorSession session(&async);
    session.initialize(std::move(loaded));
    session.findText(QStringLiteral("NEEDLE"));
    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QCOMPARE(session.searchState()->totalMatchCount(), 40);
    QCOMPARE(session.searchState()->currentMatch().offset, 32);

    QElapsedTimer timer;
    timer.start();
    session.replaceCurrent(QStringLiteral("NEEDLE"), QStringLiteral("DONE__"));
    verifyElapsedBelow("100MiB incremental single replace", timer.elapsed(), 100);

    QCOMPARE(session.document()->text(32, 6), QStringLiteral("DONE__"));
    QCOMPARE(session.searchState()->totalMatchCount(), 0);
    QTest::qWait(220);
    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QCOMPARE(session.searchState()->totalMatchCount(), 39);
    QVERIFY(session.searchState()->hasCompleteMatchSet());
    QCOMPARE(session.searchState()->currentMatch().offset, 1024 * 1024 + 32);
    QCOMPARE(async.submittedTaskCount(), 2);
}

void EditorCoreTests::singleReplaceFallsBackWhenBoundaryCreatesMatch()
{
    TestEditorSession session;
    session.initialize(makeDocument(QStringLiteral("abcc")));
    session.findText(QStringLiteral("abc"));
    QCOMPARE(session.searchState()->totalMatchCount(), 1);

    session.replaceCurrent(QStringLiteral("abc"), QStringLiteral("ab"));

    QCOMPARE(session.document()->allText(), QStringLiteral("abc"));
    QCOMPARE(session.searchState()->totalMatchCount(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(
        session.searchState()->totalMatchCount(),
        1,
        5000);
    QCOMPARE(session.searchState()->currentMatch().offset, 0);
}

void EditorCoreTests::replaceAllStillWorksAtLimit()
{
    QString text;
    text.reserve(2 * 1024);
    for (int i = 0; i < 1000; ++i) {
        text.append(QStringLiteral("G "));
    }

    TestEditorSession session;
    session.initialize(makeDocument(text));
    session.findText(QStringLiteral("G"));

    QCOMPARE(session.searchState()->totalMatchCount(), 1000);
    QVERIFY(session.searchState()->hasCompleteMatchSet());

    session.replaceAll(QStringLiteral("G"), QStringLiteral("X"));
    QVERIFY(!session.document()->allText().contains(QLatin1Char('G')));
    QCOMPARE(session.document()->allText().count(QLatin1Char('X')), 1000);

    session.undo();
    QCOMPARE(session.document()->allText(), text);
}

void EditorCoreTests::workspaceLoadingTracksOpenAndSave()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString filePath = tempDir.filePath(QStringLiteral("sample.nc"));
    QVERIFY(writeUtf8File(filePath, QByteArrayLiteral("G54\nG90\nM30\n")));

    EditorWorkspace workspace;
    QSignalSpy loadingSpy(&workspace, &EditorWorkspace::loadingChanged);
    QSignalSpy errorSpy(&workspace, &EditorWorkspace::errorOccurred);

    workspace.openFile(filePath);
    QVERIFY(workspace.isLoading());
    QTRY_COMPARE_WITH_TIMEOUT(workspace.sessionCount(), 1, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.isLoading(), 5000);
    QCOMPARE(errorSpy.count(), 0);
    QVERIFY(loadingSpy.count() >= 2);

    auto* session = qobject_cast<EditorSession*>(workspace.activeSessionObject());
    QVERIFY(session);
    session->insertText(QStringLiteral("N10 "));
    QVERIFY(session->isDirty());

    loadingSpy.clear();
    workspace.saveActiveSession();
    QVERIFY(workspace.isLoading());

    workspace.saveActiveSession();
    QVERIFY(workspace.isLoading());

    QTRY_VERIFY_WITH_TIMEOUT(!workspace.isLoading(), 5000);
    QCOMPARE(errorSpy.count(), 1);
    QVERIFY(loadingSpy.count() >= 2);
    QVERIFY(!session->isDirty());
}

void EditorCoreTests::workspaceLoadingTracks100MiBOpenAndSave()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QByteArray row("G01 X123.456 Y789.012 Z-3.210 F1000\n");
    const int targetBytes = 40 * 1024 * 1024;
    const int rowCount = targetBytes / row.size();
    const int expectedLength = rowCount * row.size();
    const QString filePath = tempDir.filePath(QStringLiteral("workspace-large.nc"));
    QVERIFY(writeRepeatedUtf8Rows(filePath, row, rowCount));

    EditorWorkspace workspace;
    QSignalSpy loadingSpy(&workspace, &EditorWorkspace::loadingChanged);
    QSignalSpy errorSpy(&workspace, &EditorWorkspace::errorOccurred);
    qreal highestLoadProgress = 0.0;
    qreal highestSaveProgress = 0.0;
    connect(&workspace, &EditorWorkspace::ioStateChanged, this, [&]() {
        if (workspace.ioStatus().startsWith(QStringLiteral("Loading"))) {
            highestLoadProgress = std::max(highestLoadProgress, workspace.ioProgress());
        } else if (workspace.ioStatus().startsWith(QStringLiteral("Saving"))) {
            highestSaveProgress = std::max(highestSaveProgress, workspace.ioProgress());
        }
    });

    workspace.openFile(filePath);
    QVERIFY(workspace.isLoading());
    QTRY_COMPARE_WITH_TIMEOUT(workspace.sessionCount(), 1, 30000);
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.isLoading(), 30000);
    QCOMPARE(errorSpy.count(), 0);
    QVERIFY(loadingSpy.count() >= 2);
    QVERIFY(highestLoadProgress > 0.0);

    auto* session = qobject_cast<EditorSession*>(workspace.activeSessionObject());
    QVERIFY(session);
    QCOMPARE(session->document()->length(), expectedLength);
    QCOMPARE(session->document()->lineCount(), rowCount + 1);
    QCOMPARE(session->document()->lineStartOffset(1), row.size());

    EditorLineWindowModel* lineModel =
        session->lineWindowModelForTests();
    lineModel->setViewportMetrics(768.0, 30.0);
    lineModel->scrollByPixels(
        (session->document()->lineCount() / 2)
        * lineModel->lineHeight());
    QElapsedTimer interactionTimer;
    interactionTimer.start();
    lineModel->refresh();
    verifyElapsedBelow(
        "workspace 100MiB middle line-window refresh",
        interactionTimer.elapsed(),
        250);
    QVERIFY(
        lineModel->rowCount()
        <= lineModel->visibleLineCount() * 3 + 2);

    QVERIFY(workspace.beginFind());
    CurrentFindSession* findSession =
        qobject_cast<CurrentFindSession*>(
            workspace.currentFindSessionObject());
    QVERIFY(findSession);
    findSession->findText(QStringLiteral("G01"));
    QTRY_VERIFY_WITH_TIMEOUT(!findSession->isLoading(), 5000);
    QVERIFY(findSession->totalMatchCount() > 1000);
    QCOMPARE(findSession->cachedMatchCount(), 1000);
    QVERIFY(!findSession->hasCompleteMatchSet());
    QVERIFY(findSession->replaceAllStatus().contains(QStringLiteral("单个替换")));

    interactionTimer.restart();
    findSession->replaceCurrent(
        QStringLiteral("G01"),
        QStringLiteral("G00"));
    verifyElapsedBelow("workspace 100MiB limited single replace",
                       interactionTimer.elapsed(), 250);
    QCOMPARE(session->document()->text(0, 3), QStringLiteral("G00"));
    findSession->end();
    QTRY_VERIFY_WITH_TIMEOUT(session->isEnabled(), 5000);
    session->undo();
    QCOMPARE(session->document()->text(0, 3), QStringLiteral("G01"));
    QVERIFY(!session->isDirty());

    session->clearSelection();
    session->cursor()->selectRange(0, 0);
    session->insertText(QStringLiteral("N10 "));
    QVERIFY(session->isDirty());

    loadingSpy.clear();
    workspace.saveActiveSession();
    QVERIFY(workspace.isLoading());
    QVERIFY(workspace.canCancelLoading());
    workspace.cancelFileOperation();
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.isLoading(), 30000);
    QCOMPARE(errorSpy.count(), 0);
    QVERIFY(session->isDirty());

    {
        QFile unchangedFile(filePath);
        QVERIFY(unchangedFile.open(QIODevice::ReadOnly));
        QCOMPARE(unchangedFile.read(4), row.left(4));
    }

    loadingSpy.clear();
    workspace.saveActiveSession();
    QVERIFY(workspace.isLoading());
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.isLoading(), 30000);
    QCOMPARE(errorSpy.count(), 0);
    QVERIFY(loadingSpy.count() >= 2);
    QVERIFY(highestSaveProgress > 0.0);
    QVERIFY(!session->isDirty());

    QFile file(filePath);
    QVERIFY(file.exists());
    QCOMPARE(file.size(), static_cast<qint64>(expectedLength + 4));
}

void EditorCoreTests::workspaceCreatesUntitledDocumentAndSavesAsQStringPath()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString firstDirectory = tempDir.filePath(QStringLiteral("first"));
    const QString secondDirectory = tempDir.filePath(QStringLiteral("second"));
    QVERIFY(QDir().mkpath(firstDirectory));
    QVERIFY(QDir().mkpath(secondDirectory));
    const QString targetPath = QDir(firstDirectory).filePath(QStringLiteral("program.nc"));
    const QString duplicateNamePath = QDir(secondDirectory).filePath(QStringLiteral("program.nc"));

    EditorWorkspace workspace;
    QSignalSpy errorSpy(&workspace, &EditorWorkspace::errorOccurred);
    workspace.createNewDocument();
    QCOMPARE(workspace.sessionCount(), 1);
    QCOMPARE(workspace.activeIndex(), 0);

    auto* session = qobject_cast<EditorSession*>(workspace.activeSessionObject());
    QVERIFY(session);
    QCOMPARE(session->filePath(), QString());
    QCOMPARE(session->fileName(), QStringLiteral("Untitled 1.nc"));
    QVERIFY(!session->isDirty());

    session->insertText(QStringLiteral("G54\nM30\n"));
    QVERIFY(session->isDirty());
    workspace.saveActiveSession();
    QVERIFY(!workspace.isLoading());

    workspace.saveActiveSessionAs(targetPath);
    QVERIFY(workspace.isLoading());
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.isLoading(), 5000);
    QCOMPARE(errorSpy.count(), 0);
    QCOMPARE(session->filePath(), targetPath);
    QCOMPARE(session->fileName(), QStringLiteral("program.nc"));
    QVERIFY(!session->isDirty());
    QVERIFY(QFile::exists(targetPath));
    QFile savedFile(targetPath);
    QVERIFY(savedFile.open(QIODevice::ReadOnly));
    QCOMPARE(savedFile.readAll(), QByteArrayLiteral("G54\nM30\n"));

    const QString additionalPath =
        tempDir.filePath(QStringLiteral("additional.nc"));
    QVERIFY(writeUtf8File(
        additionalPath,
        QByteArrayLiteral("G90\n")));
    workspace.openAdditionalFile(additionalPath);
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.isLoading(), 5000);
    QCOMPARE(workspace.sessionCount(), 2);
    auto* secondSession = qobject_cast<EditorSession*>(workspace.activeSessionObject());
    QVERIFY(secondSession);
    QCOMPARE(secondSession->fileName(), QStringLiteral("additional.nc"));
    workspace.saveActiveSessionAs(duplicateNamePath);
    QCOMPARE(errorSpy.count(), 1);
    QVERIFY(!workspace.isLoading());
    QCOMPARE(secondSession->filePath(), additionalPath);
}

void EditorCoreTests::workspaceNewReplacesActiveSessionAfterDirtyDecision()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    EditorWorkspace workspace;
    QSignalSpy promptSpy(
        &workspace,
        &EditorWorkspace::
            pendingSessionActionConfirmationRequested);

    workspace.createNewDocument();
    auto* session =
        qobject_cast<EditorSession*>(
            workspace.activeSessionObject());
    QVERIFY(session);
    session->insertText(QStringLiteral("G54\n"));
    QPointer<EditorSession> originalSession(session);

    workspace.createNewDocument();
    QCOMPARE(workspace.sessionCount(), 1);
    QCOMPARE(workspace.activeSessionObject(), session);
    QCOMPARE(promptSpy.count(), 1);
    QCOMPARE(
        promptSpy.at(0).at(0).toString(),
        QStringLiteral("Untitled 1.nc"));
    QVERIFY(promptSpy.at(0).at(1).toBool());
    QCOMPARE(
        promptSpy.at(0).at(2).toString(),
        QStringLiteral("creating a new file"));

    workspace.cancelPendingSessionAction();
    QCOMPARE(workspace.activeSessionObject(), session);
    QCOMPARE(
        session->document()->allText(),
        QStringLiteral("G54\n"));

    workspace.createNewDocument();
    QCOMPARE(promptSpy.count(), 2);
    const QString savedPath =
        tempDir.filePath(QStringLiteral("saved-before-new.nc"));
    workspace.savePendingSessionActionAs(savedPath);
    QVERIFY(workspace.isLoading());
    QTRY_VERIFY_WITH_TIMEOUT(
        originalSession.isNull(),
        5000);
    QCOMPARE(workspace.sessionCount(), 1);
    QVERIFY(QFile::exists(savedPath));
    QFile savedFile(savedPath);
    QVERIFY(savedFile.open(QIODevice::ReadOnly));
    QCOMPARE(
        savedFile.readAll(),
        QByteArrayLiteral("G54\n"));

    auto* replacement =
        qobject_cast<EditorSession*>(
            workspace.activeSessionObject());
    QVERIFY(replacement);
    QCOMPARE(
        replacement->fileName(),
        QStringLiteral("Untitled 2.nc"));
    QCOMPARE(replacement->document()->allText(), QString());
    QVERIFY(!replacement->isDirty());
}

void EditorCoreTests::workspaceOpenReplacesActiveSessionTransactionally()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString filePath =
        tempDir.filePath(QStringLiteral("loaded.nc"));
    QVERIFY(writeUtf8File(
        filePath,
        QByteArrayLiteral("G90\nM30\n")));

    EditorWorkspace workspace;
    QSignalSpy promptSpy(
        &workspace,
        &EditorWorkspace::
            pendingSessionActionConfirmationRequested);
    QSignalSpy errorSpy(
        &workspace,
        &EditorWorkspace::errorOccurred);
    workspace.createNewDocument();
    auto* session =
        qobject_cast<EditorSession*>(
            workspace.activeSessionObject());
    QVERIFY(session);
    session->insertText(QStringLiteral("unsaved"));
    QPointer<EditorSession> originalSession(session);

    workspace.openFile(filePath);
    QCOMPARE(promptSpy.count(), 1);
    QCOMPARE(
        promptSpy.at(0).at(2).toString(),
        QStringLiteral("opening the selected file"));
    workspace.cancelPendingSessionAction();
    QCOMPARE(workspace.activeSessionObject(), session);
    QCOMPARE(
        session->document()->allText(),
        QStringLiteral("unsaved"));

    workspace.openFile(filePath);
    QCOMPARE(promptSpy.count(), 2);
    workspace.discardPendingSessionAction();
    QVERIFY(workspace.isLoading());
    QCOMPARE(workspace.activeSessionObject(), session);
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.isLoading(), 5000);
    QCOMPARE(workspace.sessionCount(), 1);
    QVERIFY(originalSession.isNull());

    auto* loadedSession =
        qobject_cast<EditorSession*>(
            workspace.activeSessionObject());
    QVERIFY(loadedSession);
    QCOMPARE(loadedSession->filePath(), filePath);
    QCOMPARE(
        loadedSession->document()->allText(),
        QStringLiteral("G90\nM30\n"));

    QPointer<EditorSession> preservedSession(loadedSession);
    const QString missingPath =
        tempDir.filePath(QStringLiteral("missing.nc"));
    workspace.openFile(missingPath);
    QVERIFY(workspace.isLoading());
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.isLoading(), 5000);
    QVERIFY(errorSpy.count() >= 1);
    QCOMPARE(
        workspace.activeSessionObject(),
        loadedSession);
    QVERIFY(!preservedSession.isNull());
    QCOMPARE(
        loadedSession->document()->allText(),
        QStringLiteral("G90\nM30\n"));
}

void EditorCoreTests::workspaceOpenAdditionalAppendsUpToLimit()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    EditorWorkspace workspace;
    QSignalSpy errorSpy(
        &workspace,
        &EditorWorkspace::errorOccurred);
    workspace.createNewDocument();

    for (int number = 2; number <= 4; ++number) {
        const QString filePath = tempDir.filePath(
            QStringLiteral("window-%1.nc").arg(number));
        QVERIFY(writeUtf8File(
            filePath,
            QByteArrayLiteral("G01\n")));
        workspace.openAdditionalFile(filePath);
        QTRY_VERIFY_WITH_TIMEOUT(
            !workspace.isLoading(),
            5000);
        QCOMPARE(workspace.sessionCount(), number);
        QCOMPARE(workspace.activeIndex(), number - 1);
    }

    const QString fifthPath =
        tempDir.filePath(QStringLiteral("window-5.nc"));
    QVERIFY(writeUtf8File(
        fifthPath,
        QByteArrayLiteral("M30\n")));
    workspace.openAdditionalFile(fifthPath);
    QCOMPARE(workspace.sessionCount(), 4);
    QVERIFY(!workspace.isLoading());
    QCOMPARE(errorSpy.count(), 1);
}

void EditorCoreTests::workspaceDirtyCloseRequiresExplicitDecision()
{
    EditorWorkspace workspace;
    QSignalSpy closePromptSpy(
        &workspace,
        &EditorWorkspace::
            pendingSessionActionConfirmationRequested);
    workspace.createNewDocument();
    auto* session = qobject_cast<EditorSession*>(workspace.activeSessionObject());
    QVERIFY(session);
    session->insertText(QStringLiteral("G54\n"));

    workspace.closeSession(0);
    QCOMPARE(workspace.sessionCount(), 1);
    QCOMPARE(closePromptSpy.count(), 1);
    QCOMPARE(
        closePromptSpy.at(0).at(0).toString(),
        QStringLiteral("Untitled 1.nc"));
    QVERIFY(closePromptSpy.at(0).at(1).toBool());
    QCOMPARE(
        closePromptSpy.at(0).at(2).toString(),
        QStringLiteral("closing the window"));

    workspace.discardPendingSessionAction();
    QCOMPARE(workspace.sessionCount(), 0);
    QCOMPARE(workspace.activeIndex(), -1);
}

void EditorCoreTests::workspaceSaveAndCloseHonorsSavedRevision()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString filePath = tempDir.filePath(QStringLiteral("save-close.nc"));
    QVERIFY(writeUtf8File(filePath, QByteArrayLiteral("G54\n")));

    EditorWorkspace workspace;
    workspace.openFile(filePath);
    QTRY_COMPARE_WITH_TIMEOUT(workspace.sessionCount(), 1, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.isLoading(), 5000);
    auto* session = qobject_cast<EditorSession*>(workspace.activeSessionObject());
    QVERIFY(session);

    session->insertText(QStringLiteral("N10 "));
    workspace.closeSession(0);
    workspace.savePendingSessionAction();
    QVERIFY(workspace.isLoading());
    QTRY_COMPARE_WITH_TIMEOUT(workspace.sessionCount(), 0, 5000);
    QFile savedFile(filePath);
    QVERIFY(savedFile.open(QIODevice::ReadOnly));
    QCOMPARE(savedFile.readAll(), QByteArrayLiteral("N10 G54\n"));

    workspace.createNewDocument();
    auto* untitled = qobject_cast<EditorSession*>(workspace.activeSessionObject());
    QVERIFY(untitled);
    untitled->insertText(QStringLiteral("M30\n"));
    const QString newPath = tempDir.filePath(QStringLiteral("new-save-close.nc"));
    workspace.closeSession(0);
    workspace.savePendingSessionActionAs(newPath);
    QTRY_COMPARE_WITH_TIMEOUT(workspace.sessionCount(), 0, 5000);
    QVERIFY(QFile::exists(newPath));
}

void EditorCoreTests::workspaceRecentFilesStayBoundedAndSaveAsAdds()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    QStringList paths;
    for (int index = 0; index < 6; ++index) {
        const QString path = tempDir.filePath(
            QStringLiteral("recent-%1.nc").arg(index));
        QVERIFY(writeUtf8File(
            path,
            QByteArrayLiteral("G54\n")));
        paths.append(path);
    }

    EditorWorkspace workspace;
    QSignalSpy recentSpy(
        &workspace,
        &EditorWorkspace::recentFilePathsChanged);
    for (int index = 0; index < paths.size(); ++index) {
        if (workspace.sessionCount() == 0) {
            workspace.openFile(paths.at(index));
        } else {
            workspace.switchSessionFile(
                0, paths.at(index));
        }
        QTRY_VERIFY_WITH_TIMEOUT(
            !workspace.isLoading(),
            5000);
        QCOMPARE(
            workspace.recentFilePaths().first(),
            QFileInfo(paths.at(index)).canonicalFilePath());
    }

    QCOMPARE(workspace.recentFilePaths().size(), 5);
    QVERIFY(!workspace.recentFilePaths().contains(
        QFileInfo(paths.first()).canonicalFilePath()));
    QCOMPARE(recentSpy.count(), 6);

    const QStringList beforeSameFile =
        workspace.recentFilePaths();
    workspace.switchSessionFile(0, paths.last());
    QCOMPARE(
        workspace.recentFilePaths(),
        beforeSameFile);

    const QString saveAsPath =
        tempDir.filePath(QStringLiteral("saved-as.nc"));
    workspace.saveActiveSessionAs(saveAsPath);
    QTRY_VERIFY_WITH_TIMEOUT(
        !workspace.isLoading(),
        5000);
    QCOMPARE(
        workspace.recentFilePaths().first(),
        QFileInfo(saveAsPath).canonicalFilePath());
    QCOMPARE(workspace.recentFilePaths().size(), 5);

    EditorWorkspace freshWorkspace;
    QVERIFY(freshWorkspace.recentFilePaths().isEmpty());
}

void EditorCoreTests::workspaceSwitchFileHandlesUntitledAndExistingWindow()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString firstPath =
        tempDir.filePath(QStringLiteral("first.nc"));
    const QString secondPath =
        tempDir.filePath(QStringLiteral("second.nc"));
    QVERIFY(writeUtf8File(
        firstPath,
        QByteArrayLiteral("G54\n")));
    QVERIFY(writeUtf8File(
        secondPath,
        QByteArrayLiteral("M30\n")));

    EditorWorkspace workspace;
    QSignalSpy promptSpy(
        &workspace,
        &EditorWorkspace::
            pendingSessionActionConfirmationRequested);
    QSignalSpy errorSpy(
        &workspace,
        &EditorWorkspace::errorOccurred);

    workspace.createNewDocument();
    auto* untitled = qobject_cast<EditorSession*>(
        workspace.activeSessionObject());
    QVERIFY(untitled);
    QPointer<EditorSession> originalUntitled(untitled);

    workspace.switchSessionFile(0, firstPath);
    QCOMPARE(promptSpy.count(), 1);
    QVERIFY(promptSpy.at(0).at(1).toBool());
    QCOMPARE(workspace.activeSessionObject(), untitled);
    workspace.cancelPendingSessionAction();
    QCOMPARE(workspace.activeSessionObject(), untitled);

    workspace.switchSessionFile(0, firstPath);
    QCOMPARE(promptSpy.count(), 2);
    QVERIFY(!workspace.savePendingSessionActionAs(
        firstPath));
    QVERIFY(!workspace.isLoading());
    QVERIFY(!originalUntitled.isNull());
    QCOMPARE(errorSpy.count(), 1);
    QCOMPARE(
        qvariant_cast<EditorErrorCode>(
            errorSpy.at(0).at(0)),
        EditorErrorCode::SavePathConflictsWithTarget);

    const QString savedUntitledPath =
        tempDir.filePath(QStringLiteral("saved-untitled.nc"));
    QVERIFY(workspace.savePendingSessionActionAs(
        savedUntitledPath));
    QTRY_VERIFY_WITH_TIMEOUT(
        !workspace.isLoading(),
        5000);
    QVERIFY(originalUntitled.isNull());
    QCOMPARE(
        qobject_cast<EditorSession*>(
            workspace.activeSessionObject())->filePath(),
        QFileInfo(firstPath).canonicalFilePath());
    QCOMPARE(
        workspace.recentFilePaths().at(0),
        QFileInfo(firstPath).canonicalFilePath());
    QCOMPARE(
        workspace.recentFilePaths().at(1),
        QFileInfo(savedUntitledPath).canonicalFilePath());

    workspace.openAdditionalFile(secondPath);
    QTRY_VERIFY_WITH_TIMEOUT(
        !workspace.isLoading(),
        5000);
    QCOMPARE(workspace.sessionCount(), 2);
    workspace.setActiveIndex(0);
    auto* firstSession = qobject_cast<EditorSession*>(
        workspace.activeSessionObject());
    QVERIFY(firstSession);
    firstSession->insertText(QStringLiteral("N10 "));
    QVERIFY(firstSession->isDirty());

    workspace.switchSessionFile(0, secondPath);
    QCOMPARE(workspace.activeIndex(), 1);
    QCOMPARE(promptSpy.count(), 2);
    QVERIFY(firstSession->isDirty());
    QCOMPARE(
        firstSession->document()->allText(),
        QStringLiteral("N10 G54\n"));
}

int runArchitectureTests(int argc, char** argv);

int main(int argc, char** argv)
{
    if (qgetenv("QSG_RENDER_LOOP").isEmpty()) {
        qputenv("QSG_RENDER_LOOP", "threaded");
    }
    QGuiApplication application(argc, argv);
    const QString openSansPath =
        QFINDTESTDATA(
            "../resources/fonts/OpenSans-Regular.ttf");
    QFontDatabase::addApplicationFont(openSansPath);
    QFontDatabase::addApplicationFont(
        QStringLiteral("C:/Windows/Fonts/msyh.ttc"));
    if (qEnvironmentVariableIsSet("EDITOR_ARCHITECTURE_TESTS_ONLY")) {
        return runArchitectureTests(argc, argv);
    }
    EditorCoreTests coreTests;
    const int coreResult = QTest::qExec(&coreTests, argc, argv);
    char* architectureArguments[] = { argv[0] };
    const int architectureResult = runArchitectureTests(1, architectureArguments);
    return coreResult != 0 || architectureResult != 0;
}

#include "tst_editorcore.moc"
