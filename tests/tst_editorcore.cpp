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
#include "layout/EditorViewLayout.h"
#include "parsing/ParserService.h"
#include "qmlitems/EditorViewItem.h"
#include "rendering/RenderFrame.h"
#include "rendering/Renderer.h"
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
#include <QPainter>
#include <QPointer>
#include <QQmlComponent>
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

bool hasNonBackgroundPixels(const QImage& image)
{
    const QColor background(15, 22, 35);
    for (int y = 0; y < image.height(); y += 8) {
        for (int x = 0; x < image.width(); x += 8) {
            const QColor pixel = image.pixelColor(x, y);
            if (pixel.alpha() > 0 && pixel.rgb() != background.rgb()) {
                return true;
            }
        }
    }
    return false;
}

void paintSession(EditorSession& session, QImage& image)
{
    QPainter painter(&image);
    const RenderFrame frame = session.buildRenderFrame(
        QRectF(
            QPointF(0.0, 0.0),
            QSizeF(image.width(), image.height())),
        1.0);
    Renderer renderer;
    renderer.paint(painter, frame);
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
    void floatingActionMenuStaysInsideShrinkingPane();
    void recentFileComboBoxModelsAndBounds();
    void normalizedScrollBarMapsBottomToFullRange();
    void findDialogQueuesActionsUntilSearchCompletes();
    void editorStyleUsesConfiguredFontAndLineIndicator();
    void paintedViewFontScalingIsBoundedAndSessionLocal();
    void scrollSummaryTracksCursorLineIndependentlyOfViewport();
    void nonAsciiTextUsesFontLayoutForGeometryAndHitTesting();
    void layoutSnapshotMapsAsciiChineseAndPreedit();
    void layoutCacheReusesAndInvalidatesPreparedLines();
    void layoutCacheRemainsBoundedAcrossLongScroll();
    void rendererPaintsNonAsciiText();
    void renderFrameContainsDetachedGlyphRuns();
    void renderFrameRejectsForeignThreadWithoutTerminating();
    void documentModelRandomEditsMatchPlainTextModel();
    void workspaceTaskManagerRejectsConcurrentWork();
    void workspaceTaskManagerRetainsCanceledTaskUntilWorkerFinishes();
    void editorErrorUtilMapsStableMessages();
    void consecutiveTypingUsesBoundedRopeLeaves();
    void sessionUndoRedoPropertiesTrackHistoryBranches();
    void disabledSessionCanExitMultiSelectMode();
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
    void inputMethodPreeditCommitsAsSingleUndoableCommand();
    void inputMethodUsesShapedPreeditAdvance();
    void inputMethodKeepsNewPreeditWhenEventAlsoCommitsText();
    void inputMethodReplacementRangeIsHonored();
    void inputMethodQueryStaysBoundedOn100MiBDocument();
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
    void singleLine100MiBDeleteAllUndoUsesCachedLineStarts();
    void largeChunkedDocumentSelectionExtractionStaysBounded();
    void largeDocumentRendererPaintsVisibleRangeOnly();
    void tenMiBHundredThousandLineEditingAndScrollStayResponsive();
    void largeDocumentLayoutNavigationStaysBounded();
    void largeDocumentKeyboardNavigationStaysBounded();
    void repeatedEdgeSelectionContinuesScrollingAndExtendingSelection();
    void threadedQuickWindowSelectionStressStaysOnOwnedThreads();
    void edgeSelectionStopsAtConfiguredLimit();
    void largeDocumentVirtualScrollPositionStaysBounded();
    void longLineSelectionAndPaintClipToVisibleColumns();
    void layoutUsesRenderedFontAdvanceForSearchGeometry();
    void singleLine100MiBVisibleInteractionStaysBounded();
    void singleLine100MiBHorizontalScrollStaysBounded();
    void horizontalScrollClampsWhenLongLineLeavesViewport();
    void parserProducesNcTextDecorations();
    void rendererDoesNotPopulateDecorationStore();
    void sessionKeepsSyntaxHighlightsDisabledWhileScrolling();
    void editingKeepsSyntaxHighlightsDisabled();
    void decorationSourcesRemainIndependent();
    void staleDecorationRevisionIsRejected();
    void documentIONormalizesAndRestoresCrLfFile();
    void documentIORejectsRawFileAboveLimit();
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

void EditorCoreTests::floatingActionMenuStaysInsideShrinkingPane()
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

    menu->setX(500.0);
    menu->setY(500.0);
    QVERIFY(QMetaObject::invokeMethod(menu, "clampPosition"));
    QVERIFY(menu->clip());
    QVERIFY(menu->width() <= boundary.width());
    QVERIFY(menu->height() <= boundary.height());
    QVERIFY(menu->property("contentWidth").toReal() <= menu->width());
    QVERIFY(menu->x() >= 0.0 && menu->x() + menu->width() <= boundary.width());
    QVERIFY(menu->y() >= 0.0 && menu->y() + menu->height() <= boundary.height());

    boundary.setWidth(70.0);
    boundary.setHeight(36.0);
    QCoreApplication::processEvents();

    QVERIFY(menu->width() <= boundary.width());
    QVERIFY(menu->height() <= boundary.height());
    QVERIFY(menu->property("contentWidth").toReal() <= menu->width());
    QVERIFY(menu->x() >= 0.0 && menu->x() + menu->width() <= boundary.width());
    QVERIFY(menu->y() >= 0.0 && menu->y() + menu->height() <= boundary.height());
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

void EditorCoreTests::editorStyleUsesConfiguredFontAndLineIndicator()
{
    EditorSession session;
    QVERIFY(session.initialize(
        makeDocument(QStringLiteral("G54\nM30\n"))));
    session.viewLayoutForTests()->setViewportSize(
        QSizeF(360.0, 90.0));
    session.updateVisibleRange();

    const QFont font = session.editorFont();
    QCOMPARE(font.pixelSize(), 18);
    QCOMPARE(font.weight(), static_cast<int>(QFont::Normal));
    QCOMPARE(font.letterSpacing(), 0.0);
    QVERIFY(
        QFontInfo(font).family().contains(
            QStringLiteral("Open Sans"),
            Qt::CaseInsensitive));
    QCOMPARE(
        session.viewLayoutForTests()->lineHeight(),
        30.0);

    const qreal gutter =
        session.viewLayoutForTests()->gutterWidth();
    session.setCursorFromPoint(
        QPointF(gutter + 8.0, 35.0),
        false);
    QCOMPARE(session.cursor()->line(), 1);

    const RenderFrame frame = session.buildRenderFrame(
        QRectF(0.0, 0.0, 360.0, 90.0),
        1.0);
    QCOMPARE(
        frame.theme.text,
        QColor(QStringLiteral("#FFFFFF")));
    QCOMPARE(
        frame.theme.currentLine,
        QColor(QStringLiteral("#00472E")));
    QCOMPARE(
        frame.theme.lineIndicator,
        QColor(QStringLiteral("#FFFFFF")));
    QCOMPARE(
        frame.theme.selection,
        QColor(QStringLiteral("#00472E")));
    QCOMPARE(
        frame.theme.search,
        QColor(QStringLiteral("#457ECE")));
    QCOMPARE(
        frame.theme.currentSearch,
        QColor(QStringLiteral("#457ECE")));
    QCOMPARE(
        frame.theme.currentSearchBorder,
        QColor(QStringLiteral("#457ECE")));
    QCOMPARE(frame.currentLineRect.y(), 30.0);
    QCOMPARE(frame.currentLineRect.height(), 30.0);
    QCOMPARE(
        frame.currentLineIndicatorRect.size(),
        QSizeF(24.0, 24.0));
    const QRectF triangleBounds =
        frame.currentLineIndicator.boundingRect();
    QCOMPARE(triangleBounds.width(), 12.0);
    QCOMPARE(triangleBounds.height(), 14.0);
    QVERIFY(!frame.lines.at(1).fixedAdvance);

    QImage image(
        360, 90, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    paintSession(session, image);
    QCOMPARE(
        image.pixelColor(1, 45),
        QColor(QStringLiteral("#00472E")));
    QCOMPARE(
        image.pixelColor(1, 15),
        frame.theme.gutterBackground);
    const QPointF indicatorCenter =
        frame.currentLineIndicatorRect.center();
    QCOMPARE(
        image.pixelColor(
            static_cast<int>(indicatorCenter.x() - 2.0),
            static_cast<int>(indicatorCenter.y())),
        QColor(QStringLiteral("#FFFFFF")));
}

void EditorCoreTests::paintedViewFontScalingIsBoundedAndSessionLocal()
{
    EditorSession first;
    EditorSession second;
    QVERIFY(first.initialize(makeDocument(
        QStringLiteral("G54\nG01 X10\nM30\n"))));
    QVERIFY(second.initialize(makeDocument(
        QStringLiteral("G55\nM30\n"))));
    first.setViewportSize(QSizeF(640.0, 300.0));
    second.setViewportSize(QSizeF(640.0, 300.0));

    QSignalSpy fontSpy(
        &first,
        &EditorSession::editorFontPixelSizeChanged);
    QCOMPARE(first.editorFontPixelSize(), 18);
    QCOMPARE(second.editorFontPixelSize(), 18);

    first.setEditorFontPixelSize(26);
    QCOMPARE(first.editorFontPixelSize(), 26);
    QCOMPARE(first.editorFont().pixelSize(), 26);
    QCOMPARE(second.editorFontPixelSize(), 18);
    QCOMPARE(fontSpy.count(), 1);

    first.setEditorFontPixelSize(100);
    QCOMPARE(first.editorFontPixelSize(), 32);
    first.setEditorFontPixelSize(1);
    QCOMPARE(first.editorFontPixelSize(), 12);

    first.setEnabled(false);
    first.setEditorFontPixelSize(24);
    QCOMPARE(first.editorFontPixelSize(), 12);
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
    session.viewLayoutForTests()->setViewportSize(QSizeF(600.0, 100.0));
    session.updateVisibleRange();
    QSignalSpy summarySpy(&session, &EditorSession::scrollSummaryChanged);

    session.setVerticalScrollPosition(0.5);
    QVERIFY(session.viewLayoutForTests()->firstVisibleLine() > 1);
    QVERIFY(session.scrollSummary().startsWith(QStringLiteral("1/100")));

    const int cursorLine = 74;
    const int cursorOffset = session.document()->lineStartOffset(cursorLine);
    session.cursor()->selectRange(cursorOffset, cursorOffset);
    QVERIFY(session.scrollSummary().startsWith(QStringLiteral("75/100")));
    QVERIFY(summarySpy.count() > 0);

    session.setVerticalScrollPosition(1.0);
    QVERIFY(session.scrollSummary().contains(QStringLiteral("(100%)")));
}

void EditorCoreTests::nonAsciiTextUsesFontLayoutForGeometryAndHitTesting()
{
    const QString text =
        QStringLiteral("fa\u4F60\u597D\n\u52E4\u7684");
    EditorSession session;
    session.initialize(makeDocument(text));
    session.setViewportSize(QSizeF(400.0, 100.0));
    EditorViewLayout* layout = session.viewLayoutForTests();

    session.cursor()->setPosition(4);
    const EditorLayoutSnapshot snapshot =
        layout->prepareLayout();
    const QRectF cursor = snapshot.cursorRect(4);
    QVERIFY(cursor.isValid());

    const qreal thirdStart = snapshot.cursorRect(2).x();
    const qreal thirdEnd = snapshot.cursorRect(3).x();
    QCOMPARE(snapshot.offsetAtViewPoint(
                 QPointF(
                     thirdStart
                         + (thirdEnd - thirdStart) * 0.75,
                     10.0)),
             3);

    SelectionRange selection;
    selection.anchor = 2;
    selection.head = 4;
    const QVector<QRectF> rects =
        snapshot.rectsForRange(selection);
    QCOMPARE(rects.size(), 1);
    QVERIFY(qAbs(
        rects.first().width()
            - (snapshot.cursorRect(4).x()
               - snapshot.cursorRect(2).x())) < 0.01);
}

void EditorCoreTests::layoutSnapshotMapsAsciiChineseAndPreedit()
{
    const QString text =
        QStringLiteral("G01 \u4F60\u597D X1\n\u52E4\u7684");
    EditorSession session;
    session.initialize(makeDocument(text));
    session.setViewportSize(QSizeF(500.0, 100.0));

    const EditorLayoutSnapshot snapshot =
        session.viewLayoutForTests()->prepareLayout(
            QStringLiteral("\u4E2D\u6587"), 1);
    QCOMPARE(snapshot.documentRevision, session.document()->revision());
    QCOMPARE(snapshot.lines.size(), 2);
    QVERIFY(snapshot.lines.first().textLayout);
    QVERIFY(snapshot.preedit.textLayout);
    QVERIFY(snapshot.preedit.cursorAdvance > 0.0);

    const QVector<int> offsets = { 0, 4, 5, 6, 7, 9 };
    for (int offset : offsets) {
        const QRectF cursor = snapshot.cursorRect(offset);
        QVERIFY(cursor.isValid());
        QCOMPARE(
            snapshot.offsetAtViewPoint(
                QPointF(cursor.x() + 0.1, cursor.center().y())),
            offset);
    }

    const QRectF preeditCursor = snapshot.preeditCursorRect(6);
    QVERIFY(qAbs(
        preeditCursor.x()
            - snapshot.cursorRect(6).x()
            - snapshot.preedit.cursorAdvance) < 0.01);
}

void EditorCoreTests::layoutCacheReusesAndInvalidatesPreparedLines()
{
    EditorSession session;
    session.initialize(makeDocument(
        QStringLiteral("\u4F60\u597D\n\u52E4\u7684\n\u672B\u884C")));
    session.setViewportSize(QSizeF(500.0, 100.0));
    EditorViewLayout* layout = session.viewLayoutForTests();

    const EditorLayoutSnapshot before = layout->prepareLayout();
    QCOMPARE(before.lines.size(), 3);
    const std::shared_ptr<QTextLayout> firstLayout =
        before.lines.at(0).textLayout;
    const std::shared_ptr<QTextLayout> editedLayout =
        before.lines.at(1).textLayout;
    const std::shared_ptr<QTextLayout> trailingLayout =
        before.lines.at(2).textLayout;
    const int preparedBefore = layout->preparedLineCountForTests();

    session.cursor()->setPosition(
        session.document()->lineStartOffset(1) + 1);
    session.insertText(QStringLiteral("A"));
    const EditorLayoutSnapshot after = layout->prepareLayout();

    QCOMPARE(after.lines.at(0).textLayout, firstLayout);
    QVERIFY(after.lines.at(1).textLayout != editedLayout);
    QCOMPARE(after.lines.at(2).textLayout, trailingLayout);
    QCOMPARE(
        after.lines.at(2).lineStartOffset,
        session.document()->lineStartOffset(2));
    QCOMPARE(
        layout->preparedLineCountForTests(),
        preparedBefore + 1);
}

void EditorCoreTests::layoutCacheRemainsBoundedAcrossLongScroll()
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
    session.setViewportSize(QSizeF(500.0, 60.0));
    EditorViewLayout* layout = session.viewLayoutForTests();

    const EditorLayoutSnapshot first = layout->prepareLayout();
    const std::shared_ptr<QTextLayout> sharedLine =
        first.lines.at(1).textLayout;
    session.setScroll(0.0, layout->lineHeight());
    const EditorLayoutSnapshot second = layout->prepareLayout();
    QCOMPARE(second.lines.at(0).lineNumber, 1);
    QCOMPARE(second.lines.at(0).textLayout, sharedLine);

    for (int line = 0; line < 400; ++line) {
        session.setScroll(0.0, line * layout->lineHeight());
        layout->prepareLayout();
    }
    QVERIFY(layout->cachedLineCountForTests() <= 256);
}

void EditorCoreTests::rendererPaintsNonAsciiText()
{
    EditorSession session;
    session.initialize(makeDocument(
        QStringLiteral("fa\u4F60\u597D")));
    session.setViewportSize(QSizeF(320.0, 80.0));

    QImage image(
        320, 80, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    paintSession(session, image);

    const EditorLayoutSnapshot snapshot =
        session.viewLayoutForTests()->prepareLayout();
    const int left = std::max(
        0,
        static_cast<int>(
            std::floor(snapshot.cursorRect(2).x())));
    const int right = std::min(
        image.width(),
        static_cast<int>(
            std::ceil(snapshot.cursorRect(4).x())));
    const int bottom = std::min(
        image.height(),
        static_cast<int>(
            std::ceil(session.viewLayoutForTests()->lineHeight())));
    int brightPixels = 0;
    for (int y = 0; y < bottom; ++y) {
        for (int x = left; x < right; ++x) {
            const QColor color = image.pixelColor(x, y);
            if (color.blue() > 140
                && color.red() + color.green() + color.blue() > 350) {
                ++brightPixels;
            }
        }
    }
    QVERIFY(brightPixels > 10);
}

void EditorCoreTests::renderFrameContainsDetachedGlyphRuns()
{
    EditorSession session;
    session.initialize(makeDocument(
        QStringLiteral("fa\u4F60\u597D\nG54")));
    session.setViewportSize(QSizeF(320.0, 80.0));

    const EditorLayoutSnapshot layout =
        session.viewLayoutForTests()->prepareLayout();
    const RenderFrame frame = session.buildRenderFrame(
        QRectF(0.0, 0.0, 320.0, 80.0), 1.0);

    QVERIFY(!layout.lines.isEmpty());
    QVERIFY(!frame.lines.isEmpty());
    QVERIFY(layout.lines.first().textLayout);
    QVERIFY(!frame.lines.first().glyphRuns.isEmpty());
    QCOMPARE(frame.lines.first().text,
             layout.lines.first().text);
}

void EditorCoreTests::renderFrameRejectsForeignThreadWithoutTerminating()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("G54\n")));
    QSignalSpy errorSpy(
        &session, &EditorSession::errorOccurred);

    RenderFrame fallback;
    std::thread worker([&]() {
        fallback = session.buildRenderFrame(
            QRectF(0.0, 0.0, 320.0, 80.0),
            1.0);
    });
    worker.join();
    QCoreApplication::processEvents();

    QCOMPARE(errorSpy.count(), 1);
    QCOMPARE(fallback.exposedRect,
             QRectF(0.0, 0.0, 320.0, 80.0));
    QVERIFY(fallback.lines.isEmpty());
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

void EditorCoreTests::disabledSessionCanExitMultiSelectMode()
{
    EditorSession session;
    QVERIFY(session.initialize(
        makeDocument(QStringLiteral("G54\n"))));
    session.setMultiSelectMode(true);
    session.cursor()->selectRange(0, 3);
    QVERIFY(session.multiSelectMode());
    QVERIFY(session.hasSelection());

    session.setEnabled(false);
    session.setMultiSelectMode(false);
    QVERIFY(!session.multiSelectMode());
    QVERIFY(!session.hasSelection());

    session.setMultiSelectMode(true);
    QVERIFY(!session.multiSelectMode());
}

void EditorCoreTests::documentLengthLimitAcceptsExactBoundary()
{
    DocumentModel document;
    const EditorErrorCode error = document.initialize(
        makeDocument(QString(
            static_cast<int>(EditorLimits::MaximumDocumentQChars),
            QLatin1Char('A'))));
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
    QVERIFY(session.initialize(makeDocument(
        QString(initialCharacters, QLatin1Char('A')))));
    QSignalSpy rejectedSpy(&session, &EditorSession::errorOccurred);
    const QString growth(EditorLimits::maximumSelectionQChars(),
                         QLatin1Char('B'));

    session.insertText(growth);
    QCOMPARE(session.document()->length(), initialCharacters);

    session.replaceRange(0, 0, growth);
    QCOMPARE(session.document()->length(), initialCharacters);

    session.replaceRanges(
        { qMakePair(0, 1), qMakePair(2, 1) }, growth);
    QCOMPARE(session.document()->length(), initialCharacters);

    session.commitInputMethodText(growth, 0, 0);
    QCOMPARE(session.document()->length(), initialCharacters);

    QCOMPARE(rejectedSpy.count(), 4);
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
    EditorViewItem item;
    item.setSession(&session);

    const QString original = session.document()->allText();
    QKeyEvent copyEvent(QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier);
    QCoreApplication::sendEvent(&item, &copyEvent);
    QVERIFY(!copyEvent.isAccepted());
    QCOMPARE(clipboard.text(), QStringLiteral("sentinel"));

    QKeyEvent cutEvent(QEvent::KeyPress, Qt::Key_X, Qt::ControlModifier);
    QCoreApplication::sendEvent(&item, &cutEvent);
    QVERIFY(!cutEvent.isAccepted());

    QKeyEvent undoEvent(QEvent::KeyPress, Qt::Key_Z, Qt::ControlModifier);
    QCoreApplication::sendEvent(&item, &undoEvent);
    QVERIFY(!undoEvent.isAccepted());
    QCOMPARE(session.document()->allText(), original);
    QCOMPARE(session.cursor()->selectionStart(), 0);
    QCOMPARE(session.cursor()->selectionEnd(), 3);
}

void EditorCoreTests::internalClipboardRejectsOversizedTextWithoutReplacingContent()
{
    EditorClipboard clipboard;
    QVERIFY(clipboard.setText(QStringLiteral("kept")));

    const QString oversized(EditorLimits::MaximumClipboardQChars + 1,
                            QLatin1Char('X'));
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

void EditorCoreTests::inputMethodPreeditCommitsAsSingleUndoableCommand()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("G54 ")));
    session.cursor()->selectRange(4, 4);
    EditorViewItem item;
    item.setSession(&session);

    QList<QInputMethodEvent::Attribute> attributes;
    attributes.append(QInputMethodEvent::Attribute(QInputMethodEvent::Cursor, 2, 1, QVariant()));
    QInputMethodEvent preedit(QStringLiteral("zhong"), attributes);
    QCoreApplication::sendEvent(&item, &preedit);

    QVERIFY(preedit.isAccepted());
    QCOMPARE(session.document()->allText(), QStringLiteral("G54 "));
    QCOMPARE(session.preeditText(), QStringLiteral("zhong"));
    QCOMPARE(session.preeditCursor(), 2);
    QVERIFY(!session.canUndo());

    QInputMethodEvent commit;
    commit.setCommitString(QStringLiteral("中"));
    QCoreApplication::sendEvent(&item, &commit);

    QVERIFY(commit.isAccepted());
    QCOMPARE(session.document()->allText(), QStringLiteral("G54 中"));
    QCOMPARE(session.preeditText(), QString());
    QVERIFY(session.canUndo());

    session.undo();
    QCOMPARE(session.document()->allText(), QStringLiteral("G54 "));
    session.redo();
    QCOMPARE(session.document()->allText(), QStringLiteral("G54 中"));
}

void EditorCoreTests::inputMethodUsesShapedPreeditAdvance()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("G54 ")));
    session.cursor()->setPosition(4);
    EditorViewItem item;
    item.setSession(&session);

    const QRectF baseCursor = session.inputMethodCursorRect();
    QList<QInputMethodEvent::Attribute> attributes;
    attributes.append(QInputMethodEvent::Attribute(
        QInputMethodEvent::Cursor, 1, 1, QVariant()));
    const QString preeditText =
        QStringLiteral("\u4E2D\u6587");
    QInputMethodEvent preedit(preeditText, attributes);
    QCoreApplication::sendEvent(&item, &preedit);

    const qreal expectedAdvance =
        session.viewLayoutForTests()->prepareLayout(
            preeditText,
            1).preedit.cursorAdvance;
    const QRectF preeditCursor = session.inputMethodCursorRect();
    QVERIFY(qAbs((preeditCursor.x() - baseCursor.x()) - expectedAdvance) < 0.01);
}

void EditorCoreTests::inputMethodKeepsNewPreeditWhenEventAlsoCommitsText()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("A")));
    session.cursor()->setPosition(1);
    EditorViewItem item;
    item.setSession(&session);

    QList<QInputMethodEvent::Attribute> attributes;
    attributes.append(QInputMethodEvent::Attribute(
        QInputMethodEvent::Cursor, 1, 1, QVariant()));
    QInputMethodEvent event(QStringLiteral("下一段"), attributes);
    event.setCommitString(QStringLiteral("中"));
    QCoreApplication::sendEvent(&item, &event);

    QCOMPARE(session.document()->allText(), QStringLiteral("A中"));
    QCOMPARE(session.preeditText(), QStringLiteral("下一段"));
    QCOMPARE(session.preeditCursor(), 1);
    QVERIFY(session.canUndo());
}

void EditorCoreTests::inputMethodReplacementRangeIsHonored()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("ABCDE")));
    session.cursor()->selectRange(3, 3);
    EditorViewItem item;
    item.setSession(&session);

    QInputMethodEvent replacement;
    replacement.setCommitString(QStringLiteral("X"), -2, 2);
    QCoreApplication::sendEvent(&item, &replacement);

    QCOMPARE(session.document()->allText(), QStringLiteral("AXDE"));
    QCOMPARE(session.cursor()->position(), 2);
    session.undo();
    QCOMPARE(session.document()->allText(), QStringLiteral("ABCDE"));
    QCOMPARE(session.cursor()->position(), 3);

    session.cursor()->selectRange(1, 4);
    QInputMethodEvent selectionCommit;
    selectionCommit.setCommitString(QStringLiteral("Z"));
    QCoreApplication::sendEvent(&item, &selectionCommit);
    QCOMPARE(session.document()->allText(), QStringLiteral("AZE"));
}

void EditorCoreTests::inputMethodQueryStaysBoundedOn100MiBDocument()
{
    const int chunkLength = 1024 * 1024;
    const int chunkCount = 40;
    const QString chunkText(chunkLength, QLatin1Char('G'));
    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("input-method-query-100MiB.nc");
    for (int i = 0; i < chunkCount; ++i) {
        loaded.chunks.append(chunkText);
    }

    EditorSession session;
    session.initialize(std::move(loaded));
    const int cursor = 20 * chunkLength;
    session.cursor()->selectRange(cursor, cursor);

    EditorViewItem item;
    item.setWidth(800.0);
    item.setHeight(400.0);
    item.setSession(&session);
    QInputMethodQueryEvent queryEvent(Qt::ImSurroundingText
                                      | Qt::ImCursorPosition
                                      | Qt::ImAbsolutePosition
                                      | Qt::ImCursorRectangle);
    QCoreApplication::sendEvent(&item, &queryEvent);

    const QString surrounding = queryEvent.value(Qt::ImSurroundingText).toString();
    QVERIFY(surrounding.length() <= 4096);
    QCOMPARE(queryEvent.value(Qt::ImCursorPosition).toInt(), 2048);
    QCOMPARE(queryEvent.value(Qt::ImAbsolutePosition).toInt(), cursor);
    QVERIFY(queryEvent.value(Qt::ImCursorRectangle).toRectF().isValid());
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
        static_cast<int>(EditorLimits::MaximumInteractiveQChars),
        QLatin1Char('A'));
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
    const int typedCount = 50000;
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
    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("random-edit-100MiB.nc");
    loaded.chunks.reserve(40);
    const QString chunk(512 * 1024, QLatin1Char('G'));
    for (int i = 0; i < 40; ++i) {
        loaded.chunks.append(chunk);
    }

    DocumentModel document;
    document.initialize(std::move(loaded));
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
    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("sustained-random-edit-100MiB.nc");
    loaded.chunks.reserve(40);
    const QString chunk(1024 * 1024, QLatin1Char('G'));
    for (int i = 0; i < 40; ++i) {
        loaded.chunks.append(chunk);
    }

    DocumentModel document;
    document.initialize(std::move(loaded));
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

void EditorCoreTests::singleLine100MiBDeleteAllUndoUsesCachedLineStarts()
{
    const int chunkLength = 1024 * 1024;
    const int chunkCount = 40;
    const int documentLength = chunkLength * chunkCount;
    const QString chunkText(chunkLength, QLatin1Char('G'));

    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("single-line-delete-all-100MiB.nc");
    loaded.chunks.reserve(chunkCount);
    for (int i = 0; i < chunkCount; ++i) {
        loaded.chunks.append(chunkText);
    }

    EditorSession session;
    session.initialize(std::move(loaded));
    QSignalSpy errorSpy(&session, &EditorSession::errorOccurred);
    session.cursor()->selectAll();
    session.deleteSelection();
    QCOMPARE(errorSpy.count(), 1);
    QCOMPARE(session.document()->length(), documentLength);
    QCOMPARE(session.document()->lineCount(), 1);
    QCOMPARE(session.document()->text(documentLength - 1, 1), QStringLiteral("G"));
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

void EditorCoreTests::largeDocumentRendererPaintsVisibleRangeOnly()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    EditorSession session;
    session.initialize(loaded);

    QImage warmupImage(64, 32, QImage::Format_ARGB32_Premultiplied);
    warmupImage.fill(Qt::transparent);
    session.viewLayoutForTests()->setViewportSize(QSizeF(warmupImage.width(), warmupImage.height()));
    session.updateVisibleRange();
    paintSession(session, warmupImage);

    QImage image(1024, 768, QImage::Format_ARGB32_Premultiplied);
    session.viewLayoutForTests()->setViewportSize(QSizeF(image.width(), image.height()));

    const QVector<int> targetLines = {
        0,
        session.document()->lineCount() / 2,
        std::max(0, session.document()->lineCount() - 40)
    };

    for (const int targetLine : targetLines) {
        image.fill(Qt::transparent);
        session.setScroll(0.0, targetLine * session.viewLayoutForTests()->lineHeight());
        session.updateVisibleRange();

        QElapsedTimer timer;
        timer.start();
        paintSession(session, image);
        verifyElapsedBelow("large document visible paint", timer.elapsed(), 250);

        QVERIFY(hasNonBackgroundPixels(image));
        QCOMPARE(session.viewLayoutForTests()->firstVisibleLine(), targetLine);
        QVERIFY(session.viewLayoutForTests()->lastVisibleLine() - session.viewLayoutForTests()->firstVisibleLine() <= 40);
    }
}

void EditorCoreTests::tenMiBHundredThousandLineEditingAndScrollStayResponsive()
{
    EditorSession session;
    QVERIFY(session.initialize(makeTenMiBHundredThousandLineDocument()));
    QCOMPARE(session.document()->lineCount(), 100001);

    QImage image(1024, 768, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    session.viewLayoutForTests()->setViewportSize(image.size());
    session.updateVisibleRange();
    paintSession(session, image);

    QElapsedTimer timer;
    timer.start();
    constexpr int ScrollFrameCount = 300;
    for (int i = 0; i < ScrollFrameCount; ++i) {
        const qreal position =
            static_cast<qreal>((i * 7919) % 100000) / 99999.0;
        session.setVerticalScrollPosition(position);
        paintSession(session, image);
    }
    verifyElapsedBelow("10MiB 100k-line scroll and paint",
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

void EditorCoreTests::largeDocumentLayoutNavigationStaysBounded()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    EditorSession session;
    session.initialize(loaded);
    session.viewLayoutForTests()->setViewportSize(QSizeF(1024.0, 768.0));

    SelectionRange wholeDocument;
    wholeDocument.anchor = 0;
    wholeDocument.head = session.document()->length();

    const QVector<int> targetLines = {
        0,
        session.document()->lineCount() / 2,
        std::max(0, session.document()->lineCount() - 40)
    };

    for (const int targetLine : targetLines) {
        session.setScroll(180.0, targetLine * session.viewLayoutForTests()->lineHeight());
        session.updateVisibleRange();

        const int visibleLineCount = session.viewLayoutForTests()->lastVisibleLine() - session.viewLayoutForTests()->firstVisibleLine() + 1;
        const int cursorOffset = session.document()->lineStartOffset(targetLine)
            + std::min(12, session.document()->lineLength(targetLine));
        const QPointF point(session.viewLayoutForTests()->gutterWidth(*session.document()) + 160.0, 120.0);

        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < 128; ++i) {
            const EditorLayoutSnapshot snapshot =
                session.viewLayoutForTests()->prepareLayout();
            const QRectF cursor = snapshot.cursorRect(cursorOffset);
            QVERIFY(cursor.isValid());

            const int offset = snapshot.offsetAtViewPoint(point);
            const int line = session.document()->lineFromOffset(offset);
            QVERIFY(line >= session.viewLayoutForTests()->firstVisibleLine());
            QVERIFY(line <= session.viewLayoutForTests()->lastVisibleLine());

            const QVector<QRectF> rects =
                snapshot.rectsForRange(wholeDocument);
            QVERIFY(rects.size() <= visibleLineCount);
        }
        verifyElapsedBelow("large document layout navigation", timer.elapsed(), 500);
    }
}

void EditorCoreTests::largeDocumentKeyboardNavigationStaysBounded()
{
    EditorSession session;
    session.initialize(makeLargeChunkedDocument());
    session.viewLayoutForTests()->setViewportSize(QSizeF(1024.0, 760.0));
    session.updateVisibleRange();

    const int middleLine = session.document()->lineCount() / 2;
    const int middleColumn = std::min(7, session.document()->lineLength(middleLine));
    session.cursor()->selectRange(
        session.document()->offsetFromLineColumn(middleLine, middleColumn),
        session.document()->offsetFromLineColumn(middleLine, middleColumn));
    EditorViewItem item;
    item.setWidth(1024.0);
    item.setHeight(760.0);
    item.setSession(&session);

    QKeyEvent homeEvent(QEvent::KeyPress, Qt::Key_Home, Qt::NoModifier);
    QCoreApplication::sendEvent(&item, &homeEvent);
    QCOMPARE(session.cursor()->position(), session.document()->lineStartOffset(middleLine));

    QKeyEvent endSelectionEvent(QEvent::KeyPress, Qt::Key_End, Qt::ShiftModifier);
    QCoreApplication::sendEvent(&item, &endSelectionEvent);
    QCOMPARE(session.cursor()->position(), session.document()->lineEndOffset(middleLine));
    QVERIFY(!session.cursor()->hasSelection());

    QKeyEvent documentEndEvent(QEvent::KeyPress, Qt::Key_End, Qt::ControlModifier);
    QKeyEvent documentStartSelectionEvent(QEvent::KeyPress, Qt::Key_Home,
                                           Qt::ControlModifier | Qt::ShiftModifier);
    QCoreApplication::sendEvent(&item, &documentEndEvent);
    QVERIFY(!documentEndEvent.isAccepted());
    QCOMPARE(session.cursor()->position(), session.document()->lineEndOffset(middleLine));
    QCoreApplication::sendEvent(&item, &documentStartSelectionEvent);
    QVERIFY(!documentStartSelectionEvent.isAccepted());
    QCOMPARE(session.cursor()->position(), session.document()->lineEndOffset(middleLine));
    QVERIFY(!session.cursor()->hasSelection());

    const int pageLineCount = static_cast<int>(session.viewLayoutForTests()->viewportSize().height()
                                               / session.viewLayoutForTests()->lineHeight());
    const int startOffset = session.document()->offsetFromLineColumn(middleLine, middleColumn);
    session.cursor()->selectRange(startOffset, startOffset);
    QKeyEvent pageDownEvent(QEvent::KeyPress, Qt::Key_PageDown, Qt::NoModifier);
    QCoreApplication::sendEvent(&item, &pageDownEvent);
    QCOMPARE(session.document()->lineFromOffset(session.cursor()->position()),
             std::min(session.document()->lineCount() - 1, middleLine + pageLineCount));
    QCOMPARE(session.document()->columnFromOffset(session.cursor()->position()), middleColumn);

    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < 128; ++i) {
        QKeyEvent endEvent(QEvent::KeyPress, Qt::Key_End, Qt::NoModifier);
        QKeyEvent homeLoopEvent(QEvent::KeyPress, Qt::Key_Home, Qt::NoModifier);
        QCoreApplication::sendEvent(&item, &endEvent);
        QCoreApplication::sendEvent(&item, &homeLoopEvent);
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
    session.viewLayoutForTests()->setViewportSize(QSizeF(320.0, 120.0));
    session.updateVisibleRange();
    session.setMultiSelectMode(true);
    session.setCursorFromPoint(QPointF(100.0, 10.0), false);
    const int anchor = session.cursor()->selection().anchor;

    for (int i = 0; i < 30; ++i) {
        session.updateSelectionFromPoint(QPointF(300.0, 118.0));
    }

    QVERIFY(session.viewLayoutForTests()->scrollY() > 500.0);
    QVERIFY(session.cursor()->selection().head > anchor);
    QVERIFY(session.cursor()->selection().end() - session.cursor()->selection().start() > 100);
}

void EditorCoreTests::threadedQuickWindowSelectionStressStaysOnOwnedThreads()
{
    EditorSession session;
    QVERIFY(session.initialize(
        makeTenMiBHundredThousandLineDocument()));

    QQuickWindow window;
    window.setGeometry(0, 0, 640, 240);
    window.setOpacity(0.01);
    EditorViewItem* item =
        new EditorViewItem(window.contentItem());
    item->setSize(QSizeF(640.0, 240.0));
    item->setSession(&session);

    QSignalSpy repaintSpy(
        &session, &EditorSession::frameInvalidated);
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.isExposed(), 5000);

    session.setMultiSelectMode(true);
    QMouseEvent press(
        QEvent::MouseButtonPress,
        QPointF(120.0, 12.0),
        Qt::LeftButton,
        Qt::LeftButton,
        Qt::NoModifier);
    QCoreApplication::sendEvent(item, &press);

    QMouseEvent move(
        QEvent::MouseMove,
        QPointF(620.0, 238.0),
        Qt::NoButton,
        Qt::LeftButton,
        Qt::NoModifier);
    QCoreApplication::sendEvent(item, &move);
    QTest::qWait(1800);

    QMouseEvent release(
        QEvent::MouseButtonRelease,
        QPointF(620.0, 238.0),
        Qt::LeftButton,
        Qt::NoButton,
        Qt::NoModifier);
    QCoreApplication::sendEvent(item, &release);

    QVERIFY(session.cursor()->hasSelection());
    QVERIFY(session.viewLayoutForTests()->scrollY() > 0.0);
    QVERIFY(repaintSpy.count() > 10);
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
    session.viewLayoutForTests()->setViewportSize(
        QSizeF(320.0, 120.0));
    session.updateVisibleRange();
    session.setMultiSelectMode(true);
    session.cursor()->setPosition(0);
    session.setScroll(
        0.0,
        55000 * session.viewLayoutForTests()->lineHeight());

    QVERIFY(!session.updateSelectionFromPoint(
        QPointF(300.0, 118.0)));
    QCOMPARE(
        session.cursor()->selectionEnd(),
        EditorLimits::maximumSelectionQChars());
}

void EditorCoreTests::largeDocumentVirtualScrollPositionStaysBounded()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    EditorSession session;
    session.initialize(loaded);
    session.viewLayoutForTests()->setViewportSize(QSizeF(1024.0, 768.0));
    session.updateVisibleRange();

    QVERIFY(session.verticalScrollSize() > 0.0);
    QVERIFY(session.verticalScrollSize() < 0.01);
    QCOMPARE(session.verticalScrollPosition(), 0.0);
    QVERIFY(session.scrollSummary().startsWith(QStringLiteral("1/")));

    session.setVerticalScrollPosition(0.5);
    QVERIFY(session.verticalScrollPosition() > 0.49);
    QVERIFY(session.verticalScrollPosition() < 0.51);
    const qreal contentHeight = session.document()->lineCount() * session.viewLayoutForTests()->lineHeight();
    const qreal maxScrollY = contentHeight - session.viewLayoutForTests()->viewportSize().height();
    const int expectedMiddleLine = static_cast<int>((maxScrollY * 0.5) / session.viewLayoutForTests()->lineHeight());
    QVERIFY(qAbs(session.viewLayoutForTests()->firstVisibleLine() - expectedMiddleLine) <= 4);

    session.setVerticalScrollPosition(2.0);
    QVERIFY(session.verticalScrollPosition() > 0.99);
    QVERIFY(session.viewLayoutForTests()->lastVisibleLine() >= session.document()->lineCount() - 2);

    session.setVerticalScrollPosition(-1.0);
    QCOMPARE(session.verticalScrollPosition(), 0.0);
    QCOMPARE(session.viewLayoutForTests()->firstVisibleLine(), 0);
}

void EditorCoreTests::longLineSelectionAndPaintClipToVisibleColumns()
{
    const QString text(2 * 1024 * 1024, QLatin1Char('G'));
    EditorSession session;
    session.initialize(makeDocument(text));

    QImage image(1024, 160, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    session.viewLayoutForTests()->setViewportSize(QSizeF(image.width(), image.height()));
    session.cursor()->selectAll();
    session.setScroll(900000.0 * session.viewLayoutForTests()->charWidth(), 0.0);

    const QVector<QRectF> rects =
        session.viewLayoutForTests()->prepareLayout().rectsForRange(
            session.cursor()->selection());
    QCOMPARE(rects.size(), 1);
    QVERIFY(rects.first().width() <= image.width());
    QVERIFY(rects.first().right() <= image.width() + session.viewLayoutForTests()->charWidth());

    QElapsedTimer timer;
    timer.start();
    paintSession(session, image);
    verifyElapsedBelow("long line selected visible paint", timer.elapsed(), 250);
    QVERIFY(hasNonBackgroundPixels(image));
}

void EditorCoreTests::layoutUsesRenderedFontAdvanceForSearchGeometry()
{
    const QString text = QStringLiteral(
        "sfafasfgdsgdsgdddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddafgdssgdsg");
    EditorSession session;
    session.initialize(makeDocument(text));
    session.viewLayoutForTests()->setViewportSize(QSizeF(1200.0, 160.0));
    session.updateVisibleRange();

    SelectionRange match;
    match.anchor = 81;
    match.head = 82;
    const QVector<QRectF> rects =
        session.viewLayoutForTests()->prepareLayout().rectsForRange(
            match);
    QCOMPARE(rects.size(), 1);

    const QFontMetricsF metrics(session.viewLayoutForTests()->editorFont());
    const qreal renderedTextX = session.viewLayoutForTests()->gutterWidth(*session.document())
        + metrics.horizontalAdvance(text.left(match.anchor));
    QVERIFY2(qAbs(rects.first().x() - renderedTextX) < 0.5,
             qPrintable(QStringLiteral("highlight x=%1, rendered text x=%2")
                            .arg(rects.first().x())
                            .arg(renderedTextX)));
    QVERIFY(qAbs(rects.first().width() - metrics.horizontalAdvance(QLatin1Char('s'))) < 0.5);
}

void EditorCoreTests::singleLine100MiBVisibleInteractionStaysBounded()
{
    const int chunkLength = 1024 * 1024;
    const int chunkCount = 40;
    const int documentLength = chunkLength * chunkCount;
    const QString chunkText(chunkLength, QLatin1Char('G'));

    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("single-line-100MiB.nc");
    loaded.chunks.reserve(chunkCount);
    for (int i = 0; i < chunkCount; ++i) {
        loaded.chunks.append(chunkText);
    }

    TestEditorSession session;
    session.initialize(std::move(loaded));
    QCOMPARE(session.document()->length(), documentLength);
    QCOMPARE(session.document()->lineCount(), 1);

    QImage image(1024, 160, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    session.viewLayoutForTests()->setViewportSize(QSizeF(image.width(), image.height()));

    const int firstVisibleColumn = 35 * 1024 * 1024;
    session.findText(QStringLiteral("Z"));
    QCOMPARE(session.searchState()->totalMatchCount(), 0);
    session.cursor()->selectRange(0, documentLength);
    session.setScroll(firstVisibleColumn * session.viewLayoutForTests()->charWidth(), 0.0);

    QElapsedTimer timer;
    timer.start();
    paintSession(session, image);
    verifyElapsedBelow("100MiB single-line visible paint", timer.elapsed(), 250);
    QVERIFY(hasNonBackgroundPixels(image));

    const qreal gutter =
        session.viewLayoutForTests()->gutterWidth(*session.document());
    const EditorLayoutSnapshot visibleLayout =
        session.viewLayoutForTests()->prepareLayout();
    const qreal targetX =
        visibleLayout.cursorRect(firstVisibleColumn + 5).x();
    timer.restart();
    session.setCursorFromPoint(
        QPointF(std::max(gutter, targetX) + 0.1, 10.0),
        false);
    verifyElapsedBelow("100MiB single-line click position", timer.elapsed(), 100);
    QCOMPARE(session.cursor()->position(), firstVisibleColumn + 5);

    timer.restart();
    session.insertText(QStringLiteral("X"));
    verifyElapsedBelow("100MiB single-line edit", timer.elapsed(), 250);
    QCOMPARE(session.document()->text(firstVisibleColumn + 5, 1), QStringLiteral("X"));

    timer.restart();
    session.undo();
    verifyElapsedBelow("100MiB single-line edit undo", timer.elapsed(), 250);
    QCOMPARE(session.document()->length(), documentLength);
    QCOMPARE(session.document()->text(firstVisibleColumn + 5, 1), QStringLiteral("G"));
}

void EditorCoreTests::singleLine100MiBHorizontalScrollStaysBounded()
{
    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("single-line-horizontal-100MiB.nc");
    loaded.chunks.reserve(40);
    const QString chunk(512 * 1024, QLatin1Char('X'));
    for (int i = 0; i < 40; ++i) {
        loaded.chunks.append(chunk);
    }

    EditorSession session;
    session.initialize(std::move(loaded));
    session.viewLayoutForTests()->setViewportSize(QSizeF(800.0, 600.0));
    session.updateVisibleRange();

    QElapsedTimer timer;
    timer.start();
    QVERIFY(session.horizontalScrollSize() > 0.0);
    QVERIFY(session.horizontalScrollSize() < 0.001);
    session.setHorizontalScrollPosition(0.5);
    QVERIFY(session.horizontalScrollPosition() > 0.499);
    QVERIFY(session.horizontalScrollPosition() < 0.501);
    session.setHorizontalScrollPosition(1.0);
    QVERIFY(session.horizontalScrollPosition() > 0.999);
    session.scrollBy(1000000.0, 0.0);
    QVERIFY(session.horizontalScrollPosition() > 0.999);
    verifyElapsedBelow("100MiB single-line horizontal scroll", timer.elapsed(), 100);
}

void EditorCoreTests::horizontalScrollClampsWhenLongLineLeavesViewport()
{
    const QString shortLine = QStringLiteral("G54\n");
    const QString longLine(10000, QLatin1Char('X'));
    EditorSession session;
    session.initialize(makeDocument(shortLine + longLine + QLatin1Char('\n') + shortLine + shortLine));
    session.viewLayoutForTests()->setViewportSize(QSizeF(640.0, 20.0));

    session.setScroll(0.0, session.viewLayoutForTests()->lineHeight());
    session.setHorizontalScrollPosition(1.0);
    QVERIFY(session.viewLayoutForTests()->scrollX() > 1000.0);

    session.setScroll(session.viewLayoutForTests()->scrollX(),
                                    3.0 * session.viewLayoutForTests()->lineHeight());
    QCOMPARE(session.viewLayoutForTests()->firstVisibleLine(), 3);
    QCOMPARE(session.viewLayoutForTests()->scrollX(), 0.0);
    QCOMPARE(session.horizontalScrollPosition(), 0.0);
    QCOMPARE(session.horizontalScrollSize(), 1.0);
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

void EditorCoreTests::rendererDoesNotPopulateDecorationStore()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("G54 X1\nM30\n")));

    QImage image(640, 240, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    session.viewLayoutForTests()->setViewportSize(QSizeF(image.width(), image.height()));
    session.updateVisibleRange();
    QCOMPARE(session.decorationStore()->decorationCount(
                 DecorationSource::Syntax), 0);

    QPainter painter(&image);
    RenderFrame frame;
    frame.exposedRect = QRectF(QPointF(0.0, 0.0), image.size());
    frame.gutterRect = QRectF(0.0, 0.0, 60.0, image.height());
    frame.textClipRect = QRectF(60.0, 0.0, image.width() - 60.0, image.height());
    frame.font = session.editorFont();
    Renderer renderer;
    renderer.paint(painter, frame);
    painter.end();

    QCOMPARE(session.decorationStore()->decorationCount(
                 DecorationSource::Syntax), 0);
    session.prepareVisibleHighlights();
    QCOMPARE(session.decorationStore()->decorationCount(
                 DecorationSource::Syntax), 0);
}

void EditorCoreTests::sessionKeepsSyntaxHighlightsDisabledWhileScrolling()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    EditorSession session;
    session.initialize(loaded);

    QImage image(1024, 768, QImage::Format_ARGB32_Premultiplied);
    session.viewLayoutForTests()->setViewportSize(QSizeF(image.width(), image.height()));
    const int loadedLineCount = loadedDocumentLineCount(loaded);
    const int targetLines[] = { 0, loadedLineCount / 2, loadedLineCount - 50 };

    QElapsedTimer timer;
    timer.start();
    for (const int targetLine : targetLines) {
        image.fill(Qt::transparent);
        session.setScroll(0.0, targetLine * session.viewLayoutForTests()->lineHeight());
        session.updateVisibleRange();
        paintSession(session, image);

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

    QImage image(640, 240, QImage::Format_ARGB32_Premultiplied);
    session.viewLayoutForTests()->setViewportSize(QSizeF(image.width(), image.height()));
    image.fill(Qt::transparent);
    session.updateVisibleRange();
    paintSession(session, image);
    const int cachedBeforeEdit =
        session.decorationStore()->decorationCount(
            DecorationSource::Syntax);
    QCOMPARE(cachedBeforeEdit, 0);

    session.insertText(QStringLiteral("N10 "));
    QCOMPARE(session.decorationStore()->decorationCount(
                 DecorationSource::Syntax), 0);

    paintSession(session, image);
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

void EditorCoreTests::sessionRejectsEditAboveMaximumLineCount()
{
    LoadedDocument loaded;
    loaded.displayName = QStringLiteral("maximum-lines.nc");
    loaded.chunks.append(
        QString(EditorLimits::MaximumLineCount - 1, QLatin1Char('\n')));
    EditorSession session;
    session.initialize(std::move(loaded));
    QCOMPARE(session.document()->lineCount(), EditorLimits::MaximumLineCount);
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

    QImage image(1024, 768, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    session.viewLayoutForTests()->setViewportSize(QSizeF(image.width(), image.height()));
    session.setScroll(0.0, (session.document()->lineCount() / 2) * session.viewLayoutForTests()->lineHeight());
    session.updateVisibleRange();

    timer.restart();
    paintSession(session, image);
    verifyElapsedBelow("100MiB visible paint", timer.elapsed(), 250);
    QVERIFY(hasNonBackgroundPixels(image));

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
    QString text(windowLength - 1, QLatin1Char('X'));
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
    QString query(EditorLimits::MaximumSearchQueryLength - 1, QLatin1Char('A'));
    query.append(QLatin1Char('B'));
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
    QString chunk(1024 * 1024, QLatin1Char('A'));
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

    QImage image(1024, 768, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    session->viewLayoutForTests()->setViewportSize(QSizeF(image.width(), image.height()));
    session->setScroll(
        0.0, (session->document()->lineCount() / 2) * session->viewLayoutForTests()->lineHeight());
    session->updateVisibleRange();
    QElapsedTimer interactionTimer;
    interactionTimer.start();
    paintSession(*session, image);
    verifyElapsedBelow("workspace 100MiB middle paint", interactionTimer.elapsed(), 250);
    QVERIFY(hasNonBackgroundPixels(image));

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
