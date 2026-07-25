#include "commands/ReplaceCommand.h"
#include "commands/UndoManager.h"
#include "async/AsyncTaskService.h"
#include "clipboard/TextSliceMimeData.h"
#include "cursor/EditorCursor.h"
#include "document/DocumentModel.h"
#include "document/LineIndex.h"
#include "document/PersistentRope.h"
#include "editing/EditorLimits.h"
#include "io/DocumentIO.h"
#include "io/LoadedDocument.h"
#include "io/TextSnapshot.h"
#include "layout/EditorViewLayout.h"
#include "parsing/HighlightStore.h"
#include "qmlitems/EditorViewItem.h"
#include "rendering/Renderer.h"
#include "rendering/RenderContext.h"
#include "search/SearchState.h"
#include "session/EditorSession.h"
#include "workspace/EditorWorkspace.h"

#include <QElapsedTimer>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFontMetricsF>
#include <QFontDatabase>
#include <QImage>
#include <QInputMethodEvent>
#include <QInputMethodQueryEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QTextCodec>
#include <QtTest>

#include <cstddef>
#include <memory>

namespace {

class FixedMemoryCommand : public EditCommand {
public:
    explicit FixedMemoryCommand(std::size_t bytes)
        : m_bytes(bytes)
    {
    }

    EditResult redo(DocumentModel&) override
    {
        EditResult result;
        result.applied = true;
        return result;
    }
    EditResult undo(DocumentModel&) override
    {
        EditResult result;
        result.applied = true;
        return result;
    }
    std::size_t estimatedMemoryBytes() const override { return m_bytes; }

private:
    std::size_t m_bytes = 0;
};

LoadedDocument makeDocument(const QString& text)
{
    LoadedDocument document;
    document.filePath = QStringLiteral("unit-test.nc");
    document.text = text;
    document.encoding = QStringLiteral("UTF-8");
    document.lineEnding = QStringLiteral("\n");
    return document;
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
    QString result;
    for (const TextSpan& span : snapshot.spans) {
        result.append(span.buffer.mid(span.start, span.length));
    }
    if (!snapshot.spans.isEmpty()) {
        return result;
    }
    for (const TextChunk& chunk : snapshot.chunks) {
        result.append(chunk.text);
    }
    return snapshot.text;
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
    document.lineStarts.reserve(chunkCount * rowsPerChunk + 1);
    document.lineStarts.append(0);

    int offset = 0;
    for (int chunkIndex = 0; chunkIndex < chunkCount; ++chunkIndex) {
        QString uniqueChunkText = chunkText;
        uniqueChunkText[0] = QLatin1Char('A' + (chunkIndex % 26));

        TextChunk chunk;
        chunk.offset = offset;
        chunk.text = uniqueChunkText;
        document.chunks.append(chunk);

        for (int rowIndex = 0; rowIndex < rowsPerChunk; ++rowIndex) {
            document.lineStarts.append(offset + (rowIndex + 1) * rowLength);
        }
        offset += chunkText.length();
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

    int offset = 0;
    for (const QString& chunkText : chunkTexts) {
        TextChunk chunk;
        chunk.offset = offset;
        chunk.text = chunkText;
        document.chunks.append(chunk);
        offset += chunkText.length();
    }
    return document;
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
    session.render(&painter,
                   QRectF(QPointF(0.0, 0.0), QSizeF(image.width(), image.height())),
                   1.0);
}

bool compactDocumentSynchronously(DocumentModel& document,
                                  int chunkLength = 4 * 1024 * 1024)
{
    int attempts = 0;
    do {
        const PreparedStorageCompactionCandidate prepared =
            document.selectStorageCompactionCandidate(chunkLength);
        if (!prepared.isValid()) {
            return !document.storageCompactionRecommended();
        }
        MaterializedStorageCompactionCandidate materialized;
        materialized.text = prepared.source.toString();
        materialized.offset = prepared.offset;
        materialized.length = prepared.length;
        materialized.expectedDocumentRevision = prepared.expectedDocumentRevision;
        materialized.expectedStorageGeneration = prepared.expectedStorageGeneration;
        if (!document.commitStorageCompactionCandidate(std::move(materialized))) {
            return false;
        }
    } while (document.storageCompactionRecommended() && attempts++ < 1024);
    return !document.storageCompactionRecommended();
}

}

class EditorCoreTests : public QObject {
    Q_OBJECT

private slots:
    void persistentRopeSupportsEditingAndLineMapping();
    void persistentRopeSnapshotRemainsImmutable();
    void persistentRopeRandomEditsMatchQString();
    void persistentRopeMaintainsTreeInvariants();
    void editorCursorOwnsMovementSelectionAndPreferredColumn();
    void editorCursorClampsExternalPositionsToDocument();
    void floatingActionMenuStaysInsideShrinkingPane();
    void normalizedScrollBarMapsBottomToFullRange();
    void scrollSummaryTracksCursorLineIndependentlyOfViewport();
    void lineIndexSingleLineEditUsesDeferredSuffixDelta();
    void lineIndexSustainedFrontTypingStaysBounded();
    void lineIndexRandomCrossLineTypingStaysBounded();
    void lineIndexMaterializesDeferredDeltasForMultilineEdit();
    void lineIndexLargeStructuralEditNearTopStaysBounded();
    void lineIndexLargeDeferredOffsetsMaterializeLinearly();
    void lineIndexAdoptsLoadedStartsWithoutForegroundScan();
    void lineIndexRandomStructuralEditsMatchPlainTextModel();
    void documentModelRandomEditsMatchPlainTextModel();
    void asyncTaskServiceBoundsBackgroundWorkWithoutBlockingIo();
    void consecutiveTypingCoalescesIntoSingleAddSpan();
    void sessionUndoRedoPropertiesTrackHistoryBranches();
    void documentGrowthLimitRejectsAllGrowthPaths();
    void documentGrowthLimitAllowsNonGrowingEditsAndHistory();
    void workspaceForwardsDocumentGrowthLimitError();
    void dirtyStateTracksUndoRedoAndSavedHistoryNode();
    void standardClipboardShortcutsEditThroughController();
    void largeSelectionCopyDefersTextMaterialization();
    void cutClipboardSliceSurvivesSessionDestruction();
    void largeInternalClipboardPasteUsesSharedSliceAndSupportsUndoRedo();
    void internalSlicePasteReplacesSelectionAndRestoresItOnUndo();
    void externalClipboardTextPasteRemainsCompatible();
    void inputMethodPreeditCommitsAsSingleUndoableCommand();
    void inputMethodReplacementRangeIsHonored();
    void inputMethodQueryStaysBoundedOn100MiBDocument();
    void snapshotStaysStableAfterCoalescedAppend();
    void growingAddBufferStopsAtOneMiB();
    void textSliceStaysStableAfterCoalescedAppend();
    void textSliceCachesRelativeLineStartsForUndo();
    void textSliceEstimateIncludesLogicalTextPayload();
    void undoBudgetTrimsLargeDeletedTextPayload();
    void defaultUndoBudgetKeepsLargeDeletedTextPayload();
    void defaultUndoBudgetKeeps100MiBOversizedReplacement();
    void latestOversizedUndoCommandIsReleasedByNextCommand();
    void undoCommandBeyondOversizedSafetyLimitIsDiscarded();
    void undoBudgetTrimsLongSessionsWithoutPerCommandCompaction();
    void storageCompactionPreservesUndoSlices();
    void storageCompactionRejectsStaleGeneration();
    void editingCancelsRunningStorageCompactionAndPreservesContent();
    void controllerCompactsStorageAfterUndoBudgetTrim();
    void largeDocumentUndoCompactionMovesOffForegroundThread();
    void lowPieceCountLargeDocumentHonorsForcedBackgroundCompaction();
    void storageCompactionRepackagesPartiallyReferencedLargeBuffer();
    void storageCompactionCoalescesRepackedPiecesWithoutBreakingUndo();
    void fragmentedSmallDocumentAutoCompactsAfterManyEdits();
    void fragmented100MiBDocumentConsecutiveTypingAndUndoStayBounded();
    void fragmented100MiBDocumentConsecutiveDeletesCoalesceAndUndo();
    void fragmented100MiBDocumentCompactsInBackgroundWithoutBreakingUndo();
    void fragmented100MiBCompactionWaitsForEditingIdle();
    void fragmented100MiBDocumentRandomEditsStayInteractive();
    void sustainedRandomEditsInHighlyFragmented100MiBDocumentStayBounded();
    void largeChunkedDocumentCoreOperationsStayBounded();
    void largeChunkedDocumentFrontNewlinesUndoRedoStayBounded();
    void largeChunkedDocumentDeleteAllUndoRedoStayBounded();
    void singleLine100MiBDeleteAllUndoUsesCachedLineStarts();
    void largeChunkedDocumentSelectionExtractionStaysBounded();
    void largeDocumentRendererPaintsVisibleRangeOnly();
    void largeDocumentLayoutNavigationStaysBounded();
    void largeDocumentKeyboardNavigationStaysBounded();
    void repeatedEdgeSelectionContinuesScrollingAndExtendingSelection();
    void largeDocumentVirtualScrollPositionStaysBounded();
    void longLineSelectionAndPaintClipToVisibleColumns();
    void layoutUsesRenderedFontAdvanceForSearchGeometry();
    void singleLine100MiBVisibleInteractionStaysBounded();
    void singleLine100MiBHorizontalScrollStaysBounded();
    void horizontalScrollClampsWhenLongLineLeavesViewport();
    void visibleHighlighterTokenizesNcWordsAndComments();
    void rendererReadsHighlightStoreWithoutPopulatingIt();
    void rendererCachesHighlightsForVisibleLinesOnly();
    void editingInvalidatesVisibleHighlightCache();
    void structuralChangesRemapUnaffectedHighlightLinesAndTokens();
    void sustainedVisibleHighlightCacheRemappingStaysBounded();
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
    void batchReplaceRebuildsLineIndexOnceAndStaysCorrect();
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
    void searchStopsAtStoredMatchLimitAndDisablesReplaceAll();
    void limitedSearchFindNextAndReplaceContinuePastStoredMatches();
    void limitedSearchCanPageBackwardAcrossMultipleBatches();
    void singleReplaceUpdatesComplete100MiBResultsWithoutRescan();
    void singleReplaceFallsBackWhenBoundaryCreatesMatch();
    void replaceAllStillWorksAtLimit();
    void workspaceLoadingTracksOpenAndSave();
    void workspaceLoadingTracks100MiBOpenAndSave();
    void workspaceCreatesUntitledDocumentAndSavesAsQStringPath();
    void workspaceDirtyCloseRequiresExplicitDecision();
    void workspaceSaveAndCloseHonorsSavedRevision();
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

    TextSlice slice = rope.slice(2, 5, true);
    QCOMPARE(slice.toString(), QStringLiteral("X\nYZ\n"));
    QCOMPARE(slice.relativeLineStarts, QVector<int>({ 2, 5 }));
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
    const QString qmlPath = QDir(QCoreApplication::applicationDirPath())
                                .absoluteFilePath(QStringLiteral("../../qml/FloatingActionMenu.qml"));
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

void EditorCoreTests::normalizedScrollBarMapsBottomToFullRange()
{
    const QString qmlPath = QDir(QCoreApplication::applicationDirPath())
                                .absoluteFilePath(QStringLiteral("../../qml/NormalizedScrollBar.qml"));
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
    session.viewportController()->setViewportSize(QSizeF(600.0, 100.0));
    session.updateVisibleRange();
    QSignalSpy summarySpy(&session, &EditorSession::scrollSummaryChanged);

    session.setVerticalScrollPosition(0.5);
    QVERIFY(session.viewportController()->firstVisibleLine() > 1);
    QVERIFY(session.scrollSummary().startsWith(QStringLiteral("1/100")));

    const int cursorLine = 74;
    const int cursorOffset = session.document()->lineStartOffset(cursorLine);
    session.cursor()->selectRange(cursorOffset, cursorOffset);
    QVERIFY(session.scrollSummary().startsWith(QStringLiteral("75/100")));
    QVERIFY(summarySpy.count() > 0);

    session.setVerticalScrollPosition(1.0);
    QVERIFY(session.scrollSummary().contains(QStringLiteral("(100%)")));
}

void EditorCoreTests::lineIndexSingleLineEditUsesDeferredSuffixDelta()
{
    QVector<int> starts;
    const int lineCount = 1000000;
    starts.reserve(lineCount);
    for (int line = 0; line < lineCount; ++line) {
        starts.append(line * 10);
    }

    LineIndex index;
    index.setLineStarts(starts);

    index.replace(5, 0, QStringLiteral("X"));
    QCOMPARE(index.lineStart(0), 0);
    QCOMPARE(index.lineStart(1), 11);
    QCOMPARE(index.lineStart(lineCount - 1), (lineCount - 1) * 10 + 1);
    QCOMPARE(index.lineFromOffset(10), 0);
    QCOMPARE(index.lineFromOffset(11), 1);
    QCOMPARE(index.columnFromOffset(15), 4);

    index.replace(12, 1, QString());
    QCOMPARE(index.lineStart(1), 11);
    QCOMPARE(index.lineStart(2), 20);
    QCOMPARE(index.lineStart(lineCount - 1), (lineCount - 1) * 10);
}

void EditorCoreTests::lineIndexSustainedFrontTypingStaysBounded()
{
    const int lineCount = 3000000;
    const int lineLength = 32;
    QVector<int> starts;
    starts.reserve(lineCount);
    for (int line = 0; line < lineCount; ++line) {
        starts.append(line * lineLength);
    }

    LineIndex index;
    index.adoptLineStarts(std::move(starts));

    QElapsedTimer timer;
    timer.start();
    constexpr int insertedCharacters = 100000;
    for (int i = 0; i < insertedCharacters; ++i) {
        index.replace(1 + i, 0, QStringLiteral("X"));
    }
    verifyElapsedBelow("three-million-line sustained front typing", timer.elapsed(), 150);

    QCOMPARE(index.lineStart(0), 0);
    QCOMPARE(index.lineStart(1), lineLength + insertedCharacters);
    QCOMPARE(index.lineStart(lineCount - 1),
             (lineCount - 1) * lineLength + insertedCharacters);
}

void EditorCoreTests::lineIndexRandomCrossLineTypingStaysBounded()
{
    const int lineCount = 1000000;
    const int lineLength = 64;
    QVector<int> starts;
    starts.reserve(lineCount);
    for (int line = 0; line < lineCount; ++line) {
        starts.append(line * lineLength);
    }

    LineIndex index;
    index.adoptLineStarts(std::move(starts));
    QVector<int> editsPerLine(lineCount, 0);
    quint32 randomState = 0x13198a2eU;

    QElapsedTimer timer;
    timer.start();
    constexpr int editCount = 20000;
    for (int i = 0; i < editCount; ++i) {
        randomState = randomState * 1664525U + 1013904223U;
        const int line = static_cast<int>(randomState % static_cast<quint32>(lineCount - 1));
        index.replace(index.lineStart(line) + 1, 0, QStringLiteral("X"));
        ++editsPerLine[line];
    }
    verifyElapsedBelow("million-line random cross-line typing", timer.elapsed(), 250);

    int precedingEdits = 0;
    for (int line = 0; line < lineCount; ++line) {
        if ((line % 10000) == 0 || line == lineCount - 1) {
            QCOMPARE(index.lineStart(line), line * lineLength + precedingEdits);
        }
        precedingEdits += editsPerLine.at(line);
    }
}

void EditorCoreTests::lineIndexMaterializesDeferredDeltasForMultilineEdit()
{
    QVector<int> starts;
    starts << 0 << 10 << 20 << 30;

    LineIndex index;
    index.setLineStarts(starts);

    index.replace(5, 0, QStringLiteral("A"));
    QCOMPARE(index.lineStart(1), 11);

    index.replace(8, 0, QStringLiteral("B\nC\n"));
    QCOMPARE(index.lineCount(), 6);
    QCOMPARE(index.lineStart(0), 0);
    QCOMPARE(index.lineStart(1), 10);
    QCOMPARE(index.lineStart(2), 12);
    QCOMPARE(index.lineStart(3), 15);
    QCOMPARE(index.lineStart(4), 25);
    QCOMPARE(index.lineStart(5), 35);
}

void EditorCoreTests::lineIndexLargeStructuralEditNearTopStaysBounded()
{
    const int lineCount = 2000000;
    const int lineLength = 50;
    QVector<int> starts;
    starts.reserve(lineCount);
    for (int line = 0; line < lineCount; ++line) {
        starts.append(line * lineLength);
    }

    LineIndex index;
    index.setLineStarts(starts);

    QElapsedTimer timer;
    timer.start();
    index.replace(3, 0, QStringLiteral("A\nB"));
    verifyElapsedBelow("large line-index newline insert", timer.elapsed(), 1000);

    QCOMPARE(index.lineCount(), lineCount + 1);
    QCOMPARE(index.lineStart(1), 5);
    QCOMPARE(index.lineStart(2), lineLength + 3);
    QCOMPARE(index.lineStart(lineCount), (lineCount - 1) * lineLength + 3);
    QCOMPARE(index.lineFromOffset(lineLength + 2), 1);
    QCOMPARE(index.lineFromOffset(lineLength + 3), 2);

    timer.restart();
    index.replace(3, 3, QString());
    verifyElapsedBelow("large line-index newline remove", timer.elapsed(), 1000);

    QCOMPARE(index.lineCount(), lineCount);
    QCOMPARE(index.lineStart(1), lineLength);
    QCOMPARE(index.lineStart(lineCount - 1), (lineCount - 1) * lineLength);
    QCOMPARE(index.lineFromOffset(lineLength), 1);
}

void EditorCoreTests::lineIndexLargeDeferredOffsetsMaterializeLinearly()
{
    const int lineCount = 5000000;
    const int lineLength = 24;
    QVector<int> starts;
    starts.reserve(lineCount);
    for (int line = 0; line < lineCount; ++line) {
        starts.append(line * lineLength);
    }

    LineIndex index;
    index.setLineStarts(starts);
    index.replace(5, 0, QStringLiteral("A"));
    index.replace(50 * lineLength + 3, 0, QStringLiteral("BC"));

    QElapsedTimer timer;
    timer.start();
    index.replace(8, 0, QStringLiteral("X\nY"));
    verifyElapsedBelow("large deferred line-index materialization", timer.elapsed(), 500);

    QCOMPARE(index.lineCount(), lineCount + 1);
    QCOMPARE(index.lineStart(1), 10);
    QCOMPARE(index.lineStart(2), lineLength + 4);
    QCOMPARE(index.lineStart(52), 51 * lineLength + 6);
    QCOMPARE(index.lineStart(lineCount), (lineCount - 1) * lineLength + 6);
    QCOMPARE(index.lineFromOffset(51 * lineLength + 6), 52);
}

void EditorCoreTests::lineIndexAdoptsLoadedStartsWithoutForegroundScan()
{
    const int lineCount = 3000000;
    QVector<int> starts;
    starts.reserve(lineCount);
    for (int line = 0; line < lineCount; ++line) {
        starts.append(line * 32);
    }

    QElapsedTimer timer;
    timer.start();
    LineIndex index;
    index.adoptLineStarts(std::move(starts));
    verifyElapsedBelow("loaded line-index ownership transfer", timer.elapsed(), 100);

    QCOMPARE(index.lineCount(), lineCount);
    QCOMPARE(index.lineStart(lineCount - 1), (lineCount - 1) * 32);
    QCOMPARE(index.lineFromOffset((lineCount / 2) * 32), lineCount / 2);
}

void EditorCoreTests::lineIndexRandomStructuralEditsMatchPlainTextModel()
{
    QString text = QStringLiteral("G54\nG01 X1\nM30\n");
    LineIndex index;
    QVector<int> starts;
    starts << 0 << 4 << 11 << 15;
    index.setLineStarts(starts);

    quint32 state = 0x12345678U;
    for (int edit = 0; edit < 5000; ++edit) {
        state = state * 1664525U + 1013904223U;
        const int offset = static_cast<int>(state % static_cast<quint32>(text.length() + 1));
        state = state * 1664525U + 1013904223U;
        const int removedLength = std::min(static_cast<int>(state % 5U), text.length() - offset);
        state = state * 1664525U + 1013904223U;
        const QString inserted = (state % 5U == 0U)
            ? QStringLiteral("X\nY")
            : QString(1 + static_cast<int>(state % 3U), QLatin1Char('A' + (state % 26U)));

        index.replace(offset, removedLength, inserted);
        text.replace(offset, removedLength, inserted);

        QVector<int> expectedStarts;
        expectedStarts.append(0);
        for (int i = 0; i < text.length(); ++i) {
            if (text.at(i) == QLatin1Char('\n')) {
                expectedStarts.append(i + 1);
            }
        }
        QCOMPARE(index.lineCount(), expectedStarts.size());
        for (int line = 0; line < expectedStarts.size(); ++line) {
            QCOMPARE(index.lineStart(line), expectedStarts.at(line));
        }
        for (int sample = 0; sample < 8; ++sample) {
            state = state * 1664525U + 1013904223U;
            const int sampleOffset = static_cast<int>(state % static_cast<quint32>(text.length() + 1));
            const auto upper = std::upper_bound(expectedStarts.cbegin(), expectedStarts.cend(), sampleOffset);
            const int expectedLine = std::max(0, static_cast<int>(std::distance(expectedStarts.cbegin(), upper)) - 1);
            QCOMPARE(index.lineFromOffset(sampleOffset), expectedLine);
        }
    }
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
            const TextSlice insertedSlice = document.slice(sourceOffset, sourceLength);
            const QString insertedText = expected.mid(sourceOffset, sourceLength);
            document.replaceWithSlice(offset, removedLength, insertedSlice);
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
            document.replace(offset, removedLength, insertedText);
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

void EditorCoreTests::asyncTaskServiceBoundsBackgroundWorkWithoutBlockingIo()
{
    AsyncTaskService async;
    QSemaphore firstStarted;
    QSemaphore releaseFirst;
    QSemaphore secondStarted;

    async.submit<int>(
        QStringLiteral("search"),
        [&firstStarted, &releaseFirst]() {
            firstStarted.release();
            releaseFirst.acquire();
            return 1;
        },
        this,
        [](int) {});
    async.submit<int>(
        QStringLiteral("load"),
        [&secondStarted]() {
            secondStarted.release();
            return 2;
        },
        this,
        [](int) {});

    QTRY_COMPARE_WITH_TIMEOUT(firstStarted.available(), 1, 2000);
    QTest::qWait(50);
    QCOMPARE(secondStarted.available(), 0);
    releaseFirst.release();
    QTRY_COMPARE_WITH_TIMEOUT(secondStarted.available(), 1, 2000);
    QTRY_COMPARE_WITH_TIMEOUT(async.activeTaskCount(), 0, 5000);

    QCOMPARE(async.backgroundThreadLimit(), 1);
    QCOMPARE(async.ioThreadLimit(), 1);
    QCOMPARE(async.maintenanceThreadLimit(), 1);
}

void EditorCoreTests::consecutiveTypingCoalescesIntoSingleAddSpan()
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
    QCOMPARE(session.document()->createSnapshot().spans.size(), 1);

    session.undo();
    QCOMPARE(session.document()->allText(), QString());

    session.redo();
    QCOMPARE(session.document()->allText(), typed);
    QCOMPARE(session.document()->createSnapshot().spans.size(), 1);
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

void EditorCoreTests::documentGrowthLimitRejectsAllGrowthPaths()
{
    EditorSession session;
    const int initialCharacters = static_cast<int>(
        (EditorLimits::MaximumDocumentMemoryBytes - 512 * 1024)
        / sizeof(QChar));
    QVERIFY(session.initialize(makeDocument(
        QString(initialCharacters, QLatin1Char('A')))));
    QSignalSpy rejectedSpy(&session, &EditorSession::errorOccurred);
    const QString growth(EditorLimits::maximumSelectionQChars(),
                         QLatin1Char('B'));

    session.insertText(growth);
    QCOMPARE(session.document()->length(), initialCharacters);

    TextSlice slice;
    TextSliceSpan span;
    span.buffer = growth;
    span.length = span.buffer.length();
    slice.spans.append(span);
    slice.totalLength = span.length;
    session.insertSlice(slice);
    QCOMPARE(session.document()->length(), initialCharacters);

    session.replaceRange(0, 0, growth);
    QCOMPARE(session.document()->length(), initialCharacters);

    session.replaceRanges(
        { qMakePair(0, 1), qMakePair(2, 1) }, growth);
    QCOMPARE(session.document()->length(), initialCharacters);

    session.commitInputMethodText(growth, 0, 0);
    QCOMPARE(session.document()->length(), initialCharacters);

    QCOMPARE(rejectedSpy.count(), 5);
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
    QVERIFY(errorSpy.first().first().toString().contains(QStringLiteral("1 MiB")));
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

void EditorCoreTests::standardClipboardShortcutsEditThroughController()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("G54\nM30\n")));
    session.cursor()->selectRange(0, 3);
    EditorViewItem item;
    item.setSession(&session);

    QGuiApplication::clipboard()->setText(QStringLiteral("sentinel"));
    const QString original = session.document()->allText();
    QKeyEvent copyEvent(QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier);
    QCoreApplication::sendEvent(&item, &copyEvent);
    QVERIFY(!copyEvent.isAccepted());
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("sentinel"));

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

void EditorCoreTests::largeSelectionCopyDefersTextMaterialization()
{
    QClipboard* clipboard = QGuiApplication::clipboard();
    QVERIFY(clipboard);
    clipboard->clear();

    EditorSession session;
    session.initialize(makeLargeChunkedDocument());
    session.cursor()->selectRange(0, EditorLimits::maximumSelectionQChars());

    QElapsedTimer timer;
    timer.start();
    session.copySelection();
    verifyElapsedBelow("1MiB lazy clipboard copy", timer.elapsed(), 100);

    const QMimeData* mimeData = clipboard->mimeData();
    const auto* lazyMimeData = dynamic_cast<const TextSliceMimeData*>(mimeData);
    QVERIFY(lazyMimeData);
    QCOMPARE(lazyMimeData->textLength(), EditorLimits::maximumSelectionQChars());
    QVERIFY(!lazyMimeData->isMaterialized());
    QVERIFY(mimeData->hasText());
    QVERIFY(!lazyMimeData->isMaterialized());

    QSignalSpy errorSpy(&session, &EditorSession::errorOccurred);
    session.cursor()->selectRange(0, EditorLimits::maximumSelectionQChars() + 1);
    session.copySelection();
    QCOMPARE(clipboard->mimeData(), mimeData);
    QCOMPARE(errorSpy.count(), 1);
    QVERIFY(!lazyMimeData->isMaterialized());

    clipboard->clear();
}

void EditorCoreTests::cutClipboardSliceSurvivesSessionDestruction()
{
    QClipboard* clipboard = QGuiApplication::clipboard();
    QVERIFY(clipboard);
    clipboard->clear();

    {
        EditorSession session;
        session.initialize(makeDocument(QStringLiteral("G54\nM30\n")));
        session.cursor()->selectRange(0, 4);
        session.cutSelection();

        QCOMPARE(session.document()->allText(), QStringLiteral("M30\n"));
        const auto* lazyMimeData =
            dynamic_cast<const TextSliceMimeData*>(clipboard->mimeData());
        QVERIFY(lazyMimeData);
        QVERIFY(!lazyMimeData->isMaterialized());

        session.undo();
        QCOMPARE(session.document()->allText(), QStringLiteral("G54\nM30\n"));
    }

    QCOMPARE(clipboard->text(), QStringLiteral("G54\n"));
    const auto* lazyMimeData =
        dynamic_cast<const TextSliceMimeData*>(clipboard->mimeData());
    QVERIFY(lazyMimeData);
    QVERIFY(lazyMimeData->isMaterialized());

    clipboard->clear();
}

void EditorCoreTests::largeInternalClipboardPasteUsesSharedSliceAndSupportsUndoRedo()
{
    QClipboard* clipboard = QGuiApplication::clipboard();
    QVERIFY(clipboard);
    clipboard->clear();

    EditorSession source;
    source.initialize(makeLargeChunkedDocument());
    const int oversizedLength = EditorLimits::maximumSelectionQChars() + 1;
    clipboard->setMimeData(new TextSliceMimeData(
        source.document()->slice(0, oversizedLength)));

    const auto* lazyMimeData =
        dynamic_cast<const TextSliceMimeData*>(clipboard->mimeData());
    QVERIFY(lazyMimeData);
    QVERIFY(!lazyMimeData->isMaterialized());
    QCOMPARE(lazyMimeData->textLength(), oversizedLength);

    EditorSession target;
    target.initialize(makeDocument(QString()));
    QSignalSpy errorSpy(&target, &EditorSession::errorOccurred);

    QElapsedTimer timer;
    timer.start();
    target.pasteFromClipboard();
    verifyElapsedBelow("oversized shared-slice paste rejection", timer.elapsed(), 100);

    QCOMPARE(errorSpy.count(), 1);
    QVERIFY(!lazyMimeData->isMaterialized());
    QCOMPARE(target.document()->length(), 0);
    QCOMPARE(target.document()->lineCount(), 1);
    QVERIFY(!target.canUndo());
    QVERIFY(!target.canRedo());

    clipboard->clear();
}

void EditorCoreTests::internalSlicePasteReplacesSelectionAndRestoresItOnUndo()
{
    QClipboard* clipboard = QGuiApplication::clipboard();
    QVERIFY(clipboard);
    clipboard->clear();

    EditorSession source;
    source.initialize(makeDocument(QStringLiteral("G54\n")));
    source.cursor()->selectAll();
    source.copySelection();

    EditorSession target;
    target.initialize(makeDocument(QStringLiteral("OLD\nM30\n")));
    target.cursor()->selectRange(0, 4);
    target.pasteFromClipboard();
    QCOMPARE(target.document()->allText(), QStringLiteral("G54\nM30\n"));

    target.undo();
    QCOMPARE(target.document()->allText(), QStringLiteral("OLD\nM30\n"));
    QCOMPARE(target.cursor()->selection().start(), 0);
    QCOMPARE(target.cursor()->selection().end(), 4);

    target.redo();
    QCOMPARE(target.document()->allText(), QStringLiteral("G54\nM30\n"));

    clipboard->clear();
}

void EditorCoreTests::externalClipboardTextPasteRemainsCompatible()
{
    QClipboard* clipboard = QGuiApplication::clipboard();
    QVERIFY(clipboard);
    clipboard->clear();
    clipboard->setText(QStringLiteral("G54\r\nM30\r"));
    QVERIFY(!dynamic_cast<const TextSliceMimeData*>(clipboard->mimeData()));

    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("BEGIN\n")));
    session.cursor()->selectRange(session.document()->length(),
                                            session.document()->length());
    session.pasteFromClipboard();
    QCOMPARE(session.document()->allText(), QStringLiteral("BEGIN\nG54\nM30\n"));

    session.undo();
    QCOMPARE(session.document()->allText(), QStringLiteral("BEGIN\n"));

    clipboard->clear();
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
    loaded.lineStarts.append(0);
    for (int i = 0; i < chunkCount; ++i) {
        TextChunk chunk;
        chunk.offset = i * chunkLength;
        chunk.text = chunkText;
        loaded.chunks.append(chunk);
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
    QCOMPARE(session.document()->createSnapshot().spans.size(), 2);
}

void EditorCoreTests::growingAddBufferStopsAtOneMiB()
{
    DocumentModel document;
    document.initialize(makeDocument(QString()));

    QString block(1024 * 1024, QLatin1Char('A'));
    document.replace(0, 0, block);
    block.clear();

    document.replace(document.length(), 0, QStringLiteral("B"));

    const TextSnapshot snapshot = document.createSnapshot();
    QCOMPARE(snapshot.spans.size(), 2);
    QCOMPARE(snapshotText(snapshot).right(2), QStringLiteral("AB"));
}

void EditorCoreTests::textSliceStaysStableAfterCoalescedAppend()
{
    DocumentModel document;
    document.initialize(makeDocument(QString()));

    document.replace(0, 0, QStringLiteral("abc"));
    const TextSlice slice = document.slice(0, 3);
    QCOMPARE(slice.toString(), QStringLiteral("abc"));

    document.replace(3, 0, QStringLiteral("def"));
    QCOMPARE(document.allText(), QStringLiteral("abcdef"));
    QCOMPARE(slice.toString(), QStringLiteral("abc"));
}

void EditorCoreTests::textSliceCachesRelativeLineStartsForUndo()
{
    DocumentModel document;
    document.initialize(makeDocument(QStringLiteral("A\nBC\nD")));

    const TextSlice slice = document.slice(1, 4);
    QVERIFY(slice.lineStartsKnown);
    QCOMPARE(slice.relativeLineStarts, QVector<int>({ 1, 4 }));

    document.replace(1, 4, QString());
    QCOMPARE(document.allText(), QStringLiteral("AD"));
    QCOMPARE(document.lineCount(), 1);

    document.replaceWithSlice(1, 0, slice);
    QCOMPARE(document.allText(), QStringLiteral("A\nBC\nD"));
    QCOMPARE(document.lineCount(), 3);
    QCOMPARE(document.lineStartOffset(1), 2);
    QCOMPARE(document.lineStartOffset(2), 5);
}

void EditorCoreTests::textSliceEstimateIncludesLogicalTextPayload()
{
    const QString text(768 * 1024, QLatin1Char('A'));
    DocumentModel document;
    document.initialize(makeDocument(text));

    const TextSlice slice = document.slice(128, text.length() - 256);
    QCOMPARE(slice.length(), text.length() - 256);
    QVERIFY(slice.estimatedMemoryBytes() >= static_cast<std::size_t>(slice.length()) * sizeof(QChar));
}

void EditorCoreTests::undoBudgetTrimsLargeDeletedTextPayload()
{
    DocumentModel document;
    document.initialize(makeDocument(QString()));
    UndoManager undoManager;
    const std::size_t estimatedBytes = 128ULL * 1024ULL * 1024ULL;
    undoManager.execute(
        std::unique_ptr<EditCommand>(new FixedMemoryCommand(estimatedBytes)),
        document);

    QCOMPARE(undoManager.undoCommandCount(), 1);
    QCOMPARE(undoManager.undoMemoryBytes(), estimatedBytes);
    QVERIFY(undoManager.canUndo());
}

void EditorCoreTests::defaultUndoBudgetKeepsLargeDeletedTextPayload()
{
    DocumentModel document;
    document.initialize(makeDocument(QString()));
    UndoManager undoManager;
    for (int i = 0; i < EditorLimits::MaximumUndoCommandCount + 10; ++i) {
        undoManager.execute(
            std::unique_ptr<EditCommand>(new FixedMemoryCommand(32)), document);
    }

    QCOMPARE(undoManager.undoCommandCount(), EditorLimits::MaximumUndoCommandCount);
    QCOMPARE(undoManager.redoCommandCount(), 0);
}

void EditorCoreTests::defaultUndoBudgetKeeps100MiBOversizedReplacement()
{
    DocumentModel document;
    document.initialize(makeLargeChunkedDocument());
    const int documentLength = document.length();
    const int lineCount = document.lineCount();
    QVERIFY(documentLength >= 40 * 1024 * 1024);

    const TextSlice original = document.slice(0, documentLength);
    document.replace(0, 1, QStringLiteral("Z"));
    QCOMPARE(document.text(0, 1), QStringLiteral("Z"));

    SelectionRange beforeSelection;
    beforeSelection.anchor = 0;
    beforeSelection.head = documentLength;
    SelectionRange afterSelection;
    afterSelection.anchor = documentLength;
    afterSelection.head = documentLength;

    UndoManager undoManager;
    std::unique_ptr<EditCommand> command = ReplaceCommand::replaceSlice(
        0, documentLength, original, beforeSelection, afterSelection);

    QElapsedTimer timer;
    timer.start();
    undoManager.execute(std::move(command), document);
    verifyElapsedBelow("100MiB oversized replacement", timer.elapsed(), 1000);

    QCOMPARE(document.length(), documentLength);
    QCOMPARE(document.lineCount(), lineCount);
    QCOMPARE(document.text(0, 1), QStringLiteral("A"));
    QVERIFY(undoManager.canUndo());

    timer.restart();
    undoManager.undo(document);
    verifyElapsedBelow("100MiB oversized replacement undo", timer.elapsed(), 1000);
    QCOMPARE(document.length(), documentLength);
    QCOMPARE(document.lineCount(), lineCount);
    QCOMPARE(document.text(0, 1), QStringLiteral("Z"));

    timer.restart();
    undoManager.redo(document);
    verifyElapsedBelow("100MiB oversized replacement redo", timer.elapsed(), 1000);
    QCOMPARE(document.length(), documentLength);
    QCOMPARE(document.lineCount(), lineCount);
    QCOMPARE(document.text(0, 1), QStringLiteral("A"));
}

void EditorCoreTests::latestOversizedUndoCommandIsReleasedByNextCommand()
{
    DocumentModel document;
    document.initialize(makeDocument(QString()));
    UndoManager undoManager;
    for (int i = 0; i < EditorLimits::MaximumUndoCommandCount; ++i) {
        undoManager.execute(
            std::unique_ptr<EditCommand>(new FixedMemoryCommand(128)), document);
    }
    undoManager.execute(
        std::unique_ptr<EditCommand>(new FixedMemoryCommand(256)), document);

    QCOMPARE(undoManager.undoCommandCount(), EditorLimits::MaximumUndoCommandCount);
    QCOMPARE(undoManager.undoMemoryBytes(),
             static_cast<std::size_t>((EditorLimits::MaximumUndoCommandCount - 1) * 128 + 256));
}

void EditorCoreTests::undoCommandBeyondOversizedSafetyLimitIsDiscarded()
{
    DocumentModel document;
    document.initialize(makeDocument(QString()));
    UndoManager undoManager;
    const std::size_t largeEstimate = 512ULL * 1024ULL * 1024ULL;
    undoManager.execute(
        std::unique_ptr<EditCommand>(new FixedMemoryCommand(largeEstimate)),
        document);

    QVERIFY(undoManager.canUndo());
    QCOMPARE(undoManager.undoCommandCount(), 1);
    QCOMPARE(undoManager.undoMemoryBytes(), largeEstimate);
}

void EditorCoreTests::undoBudgetTrimsLongSessionsWithoutPerCommandCompaction()
{
    constexpr std::size_t commandBytes = 128;
    constexpr int retainedCommands = EditorLimits::MaximumUndoCommandCount;
    constexpr int totalCommands = 5000;

    UndoManager undoManager;
    DocumentModel document;
    document.initialize(makeDocument(QString()));

    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < totalCommands; ++i) {
        undoManager.execute(
            std::unique_ptr<EditCommand>(new FixedMemoryCommand(commandBytes)),
            document);
    }
    verifyElapsedBelow("long-session undo budget trimming", timer.elapsed(), 1500);

    QCOMPARE(undoManager.undoCommandCount(), retainedCommands);
    QCOMPARE(undoManager.undoMemoryBytes(), commandBytes * retainedCommands);
}

void EditorCoreTests::storageCompactionPreservesUndoSlices()
{
    QVector<QString> chunks;
    chunks << QStringLiteral("A") << QStringLiteral("BCD") << QStringLiteral("E");

    DocumentModel document;
    document.initialize(makeChunkedDocument(chunks));
    QCOMPARE(document.allText(), QStringLiteral("ABCDE"));
    QCOMPARE(document.storedBufferCount(), 3);

    UndoManager undoManager;

    SelectionRange beforeSelection;
    beforeSelection.anchor = 1;
    beforeSelection.head = 4;

    SelectionRange afterSelection;
    afterSelection.anchor = 1;
    afterSelection.head = 1;

    std::unique_ptr<EditCommand> command = ReplaceCommand::erase(
        1, 3, beforeSelection, afterSelection);
    undoManager.execute(std::move(command), document);

    QCOMPARE(document.allText(), QStringLiteral("AE"));
    const int revisionBeforeCompaction = document.revision();
    const quint64 generationBeforeCompaction = document.storageGeneration();
    QVERIFY(compactDocumentSynchronously(document));
    QCOMPARE(document.revision(), revisionBeforeCompaction);
    QVERIFY(document.storageGeneration() > generationBeforeCompaction);
    QVERIFY(!document.storageCompactionRecommended());
    QCOMPARE(document.storedBufferCount(), 1);
    QCOMPARE(document.storedBufferBytes(), static_cast<std::size_t>(2) * sizeof(QChar));

    QVERIFY(undoManager.canUndo());
    undoManager.undo(document);
    QCOMPARE(document.allText(), QStringLiteral("ABCDE"));
}

void EditorCoreTests::storageCompactionRejectsStaleGeneration()
{
    DocumentModel document;
    document.initialize(makeDocument(QString(1024 * 1024, QLatin1Char('G'))));
    document.replace(0, 600 * 1024, QString());
    QVERIFY(document.storageCompactionRecommended());

    const PreparedStorageCompactionCandidate prepared =
        document.selectStorageCompactionCandidate(document.length());
    QVERIFY(prepared.isValid());
    const quint64 preparedGeneration = prepared.expectedStorageGeneration;

    document.replace(0, 0, QStringLiteral("X"));
    QVERIFY(document.storageGeneration() > preparedGeneration);

    MaterializedStorageCompactionCandidate stale;
    stale.text = prepared.source.toString();
    stale.offset = prepared.offset;
    stale.length = prepared.length;
    stale.expectedDocumentRevision = prepared.expectedDocumentRevision;
    stale.expectedStorageGeneration = prepared.expectedStorageGeneration;
    QVERIFY(!document.commitStorageCompactionCandidate(std::move(stale)));
    QCOMPARE(document.length(), 424 * 1024 + 1);
    QCOMPARE(document.text(0, 1), QStringLiteral("X"));
}

void EditorCoreTests::editingCancelsRunningStorageCompactionAndPreservesContent()
{
    AsyncTaskService async;
    QSemaphore blockerEntered;
    QSemaphore releaseBlocker;
    async.submit<int>(
        QStringLiteral("test-blocker"),
        [&blockerEntered, &releaseBlocker]() {
            blockerEntered.release();
            releaseBlocker.acquire();
            return 1;
        },
        this,
        [](int) {});
    QVERIFY(blockerEntered.tryAcquire(1, 2000));

    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("cancel-compaction.nc");
    loaded.lineStarts.append(0);
    constexpr int chunkCount = 9000;
    const QString chunk(128, QLatin1Char('G'));
    loaded.chunks.reserve(chunkCount);
    for (int i = 0; i < chunkCount; ++i) {
        TextChunk textChunk;
        textChunk.offset = i * chunk.length();
        textChunk.text = chunk;
        loaded.chunks.append(textChunk);
    }

    WorkspaceTaskGate gate;
    EditorSession session(&async, nullptr, &gate);
    session.initialize(std::move(loaded));
    QSignalSpy compactedSpy(session.document(), &DocumentModel::storageCompacted);

    QTRY_VERIFY_WITH_TIMEOUT(session.storageCompactionRunning(), 2000);
    QCOMPARE(gate.activeType(), HeavyTaskType::Compaction);
    QVERIFY(session.isEnabled());
    QVERIFY(session.document()->storageCompactionRecommended());

    session.cursor()->setPosition(0);
    session.insertText(QStringLiteral("X"));
    QCOMPARE(session.document()->text(0, 1), QStringLiteral("X"));
    const int editedRevision = session.document()->revision();

    releaseBlocker.release();
    QTRY_VERIFY_WITH_TIMEOUT(compactedSpy.count() > 0, 10000);
    QCOMPARE(session.document()->revision(), editedRevision);
    QCOMPARE(session.document()->text(0, 1), QStringLiteral("X"));
    QCOMPARE(session.document()->length(), chunkCount * chunk.length() + 1);
    QVERIFY(!session.document()->storageCompactionRecommended());
    QTRY_COMPARE_WITH_TIMEOUT(gate.activeType(), HeavyTaskType::None, 2000);
}

void EditorCoreTests::controllerCompactsStorageAfterUndoBudgetTrim()
{
    const QString chunk(256 * 1024, QLatin1Char('G'));
    QVector<QString> chunks;
    chunks << chunk << chunk << chunk;

    DocumentModel document;
    document.initialize(makeChunkedDocument(chunks));
    QVERIFY(document.storedBufferBytes() > 0);

    UndoManager undoManager;
    SelectionRange before;
    before.anchor = 0;
    before.head = document.length();
    SelectionRange after;
    undoManager.execute(
        ReplaceCommand::erase(0, document.length(), before, after), document);
    QVERIFY(compactDocumentSynchronously(document));

    QCOMPARE(document.length(), 0);
    QCOMPARE(document.storedBufferCount(), 0);
    QCOMPARE(document.storedBufferBytes(), static_cast<std::size_t>(0));
    QVERIFY(undoManager.canUndo());
}

void EditorCoreTests::largeDocumentUndoCompactionMovesOffForegroundThread()
{
    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("foreground-compaction-100MiB.nc");
    loaded.lineStarts.append(0);
    loaded.chunks.reserve(40);
    const QString chunk(512 * 1024, QLatin1Char('G'));
    for (int i = 0; i < 40; ++i) {
        TextChunk textChunk;
        textChunk.offset = i * chunk.length();
        textChunk.text = chunk;
        loaded.chunks.append(textChunk);
    }

    AsyncTaskService async;
    EditorSession session(&async);
    session.initialize(std::move(loaded));
    QSignalSpy compactedSpy(session.document(), &DocumentModel::storageCompacted);

    QElapsedTimer timer;
    timer.start();
    constexpr int insertedFragments = 1025;
    for (int i = 0; i < insertedFragments; ++i) {
        session.replaceRange(i * 2, 0, QStringLiteral("X"));
    }
    verifyElapsedBelow("100MiB undo compaction handoff", timer.elapsed(), 250);

    QCOMPARE(compactedSpy.count(), 0);
    QTRY_VERIFY_WITH_TIMEOUT(compactedSpy.count() > 0, 10000);
    QCOMPARE(session.document()->length(),
             40 * chunk.length() + insertedFragments);
}

void EditorCoreTests::lowPieceCountLargeDocumentHonorsForcedBackgroundCompaction()
{
    AsyncTaskService async;
    EditorSession session(&async);

    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("forced-background-compaction-100MiB.nc");
    loaded.lineStarts.append(0);
    loaded.chunks.reserve(40);
    const QString chunk(512 * 1024, QLatin1Char('G'));
    for (int i = 0; i < 40; ++i) {
        TextChunk textChunk;
        textChunk.offset = i * chunk.length();
        textChunk.text = chunk;
        loaded.chunks.append(textChunk);
    }
    session.initialize(std::move(loaded));

    const int retainedLength = 1024;
    while (session.document()->length() > retainedLength) {
        const int length = std::min(512 * 1024,
                                    session.document()->length() - retainedLength);
        session.replaceRange(retainedLength, length, QString());
    }
    QVERIFY(session.document()->pieceCount() <= 2);
    QVERIFY(session.document()->storedBufferBytes()
            > static_cast<std::size_t>(retainedLength) * sizeof(QChar));

    QSignalSpy compactedSpy(session.document(), &DocumentModel::storageCompacted);
    QTRY_VERIFY_WITH_TIMEOUT(compactedSpy.count() > 0, 10000);
    QCOMPARE(session.document()->length(), retainedLength);
    QCOMPARE(session.document()->storedBufferBytes(),
             static_cast<std::size_t>(retainedLength) * sizeof(QChar));
    QCOMPARE(session.document()->text(0, retainedLength), QString(retainedLength, QLatin1Char('G')));
}

void EditorCoreTests::storageCompactionRepackagesPartiallyReferencedLargeBuffer()
{
    const QString prefix = QStringLiteral("HEADER\n");
    const QString suffix = QStringLiteral("\nM30");
    const QString middle(256 * 1024, QLatin1Char('G'));
    QVector<QString> chunks;
    chunks << (prefix + middle + suffix);

    DocumentModel document;
    document.initialize(makeChunkedDocument(chunks));

    UndoManager undoManager;
    SelectionRange before;
    before.anchor = prefix.length();
    before.head = prefix.length() + middle.length();
    SelectionRange after;
    after.anchor = prefix.length();
    after.head = prefix.length();
    undoManager.execute(
        ReplaceCommand::erase(prefix.length(), middle.length(), before, after),
        document);
    QVERIFY(compactDocumentSynchronously(document));

    QCOMPARE(document.allText(), prefix + suffix);
    QCOMPARE(document.storedBufferCount(), 1);
    QCOMPARE(document.storedBufferBytes(), static_cast<std::size_t>(document.length()) * sizeof(QChar));
    QCOMPARE(document.createSnapshot().spans.size(), 1);
    QVERIFY(undoManager.canUndo());
}

void EditorCoreTests::storageCompactionCoalescesRepackedPiecesWithoutBreakingUndo()
{
    const QString prefix = QStringLiteral("HEADER\n");
    const QString suffix = QStringLiteral("\nM30");
    const QString middle(128 * 1024, QLatin1Char('G'));
    const QString original = prefix + middle + suffix;
    QVector<QString> chunks;
    chunks << original;

    DocumentModel document;
    document.initialize(makeChunkedDocument(chunks));

    UndoManager undoManager;

    SelectionRange beforeSelection;
    beforeSelection.anchor = prefix.length();
    beforeSelection.head = prefix.length() + middle.length();

    SelectionRange afterSelection;
    afterSelection.anchor = prefix.length();
    afterSelection.head = prefix.length();

    std::unique_ptr<EditCommand> command = ReplaceCommand::erase(prefix.length(),
                                                                 middle.length(),
                                                                 beforeSelection,
                                                                 afterSelection);
    undoManager.execute(std::move(command), document);

    QVERIFY(compactDocumentSynchronously(document));
    QCOMPARE(document.allText(), prefix + suffix);
    QCOMPARE(document.createSnapshot().spans.size(), 1);
    QVERIFY(undoManager.canUndo());

    undoManager.undo(document);
    QCOMPARE(document.allText(), original);
}

void EditorCoreTests::fragmentedSmallDocumentAutoCompactsAfterManyEdits()
{
    const QString original(4096, QLatin1Char('A'));
    AsyncTaskService async;
    EditorSession session(&async);
    session.initialize(makeDocument(original));

    for (int i = 0; i < 1300; ++i) {
        const int offset = std::min(session.document()->length(), i * 3);
        session.replaceRange(offset, 0, QStringLiteral("B"));
    }

    QCOMPARE(session.document()->length(), original.length() + 1300);
    QCOMPARE(session.document()->allText().count(QLatin1Char('B')), 1300);
    QTRY_VERIFY_WITH_TIMEOUT(session.document()->pieceCount() <= 2, 10000);
    QVERIFY(session.document()->createSnapshot().spans.size() <= 2);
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
        session.mutableDocumentForTests()->replace(offset, 0, QStringLiteral("X"));
    }
    QVERIFY(session.document()->pieceCount() > fragmentCount * 2);

    const int typingOffset = 512;
    const int typedCount = 50000;
    session.cursor()->selectRange(typingOffset, typingOffset);

    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < typedCount; ++i) {
        session.insertText(QStringLiteral("Z"));
    }
    verifyElapsedBelow("fragmented 100MiB consecutive typing", timer.elapsed(), 1500);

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

void EditorCoreTests::fragmented100MiBDocumentCompactsInBackgroundWithoutBreakingUndo()
{
    const int documentLength = 40 * 1024 * 1024;
    const int chunkCount = 9000;
    const int regularChunkLength = documentLength / chunkCount;
    const QString regularChunk(regularChunkLength, QLatin1Char('G'));

    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("background-compaction-100MiB.nc");
    loaded.lineStarts.append(0);
    loaded.chunks.reserve(chunkCount + 1);
    int offset = 0;
    while (offset < documentLength) {
        TextChunk chunk;
        chunk.offset = offset;
        const int length = std::min(regularChunkLength, documentLength - offset);
        chunk.text = length == regularChunkLength ? regularChunk : QString(length, QLatin1Char('G'));
        loaded.chunks.append(chunk);
        offset += length;
    }

    AsyncTaskService async;
    EditorSession session(&async);
    session.initialize(std::move(loaded));
    const int initialPieceCount = session.document()->pieceCount();
    QVERIFY(initialPieceCount > 8192);

    session.cursor()->selectRange(10, 10);
    session.insertText(QStringLiteral("X"));
    session.insertText(QStringLiteral("Y"));
    QCOMPARE(session.document()->text(10, 2), QStringLiteral("XY"));

    QTRY_VERIFY_WITH_TIMEOUT(session.document()->pieceCount() < initialPieceCount,
                             10000);
    QCOMPARE(session.document()->length(), documentLength + 2);
    QCOMPARE(session.document()->lineCount(), 1);
    QCOMPARE(session.document()->text(10, 2), QStringLiteral("XY"));

    session.undo();
    QCOMPARE(session.document()->length(), documentLength);
    QCOMPARE(session.document()->text(10, 1), QStringLiteral("G"));

    session.redo();
    QCOMPARE(session.document()->length(), documentLength + 2);
    QCOMPARE(session.document()->text(10, 2), QStringLiteral("XY"));
}

void EditorCoreTests::fragmented100MiBCompactionWaitsForEditingIdle()
{
    const int documentLength = 40 * 1024 * 1024;
    const int chunkCount = 9000;
    const int regularChunkLength = documentLength / chunkCount;
    const QString regularChunk(regularChunkLength, QLatin1Char('G'));

    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("idle-compaction-100MiB.nc");
    loaded.lineStarts.append(0);
    loaded.chunks.reserve(chunkCount + 1);
    int offset = 0;
    while (offset < documentLength) {
        TextChunk chunk;
        chunk.offset = offset;
        const int length = std::min(regularChunkLength, documentLength - offset);
        chunk.text = length == regularChunkLength
            ? regularChunk
            : QString(length, QLatin1Char('G'));
        loaded.chunks.append(chunk);
        offset += length;
    }

    AsyncTaskService async;
    EditorSession session(&async);
    session.initialize(std::move(loaded));
    const int initialPieceCount = session.document()->pieceCount();
    QVERIFY(initialPieceCount > 8192);
    QCOMPARE(async.submittedTaskCount(), 0);

    constexpr int typedCount = 30;
    session.cursor()->selectRange(10, 10);
    for (int i = 0; i < typedCount; ++i) {
        session.insertText(QStringLiteral("X"));
        QTest::qWait(20);
        QCOMPARE(async.submittedTaskCount(), 0);
    }

    QTRY_VERIFY_WITH_TIMEOUT(async.submittedTaskCount() >= 1, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(session.document()->pieceCount() < initialPieceCount,
                             10000);
    QTest::qWait(300);
    QCOMPARE(async.submittedTaskCount(), 1);
    QCOMPARE(session.document()->length(), documentLength + typedCount);
    QCOMPARE(session.document()->text(10, typedCount),
             QString(typedCount, QLatin1Char('X')));

    session.undo();
    QCOMPARE(session.document()->length(), documentLength);
    QCOMPARE(session.document()->text(10, 1), QStringLiteral("G"));
    session.redo();
    QCOMPARE(session.document()->length(), documentLength + typedCount);
    QCOMPARE(session.document()->text(10, typedCount),
             QString(typedCount, QLatin1Char('X')));
}

void EditorCoreTests::fragmented100MiBDocumentRandomEditsStayInteractive()
{
    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("random-edit-100MiB.nc");
    loaded.lineStarts.append(0);
    loaded.chunks.reserve(40);
    const QString chunk(512 * 1024, QLatin1Char('G'));
    for (int i = 0; i < 40; ++i) {
        TextChunk textChunk;
        textChunk.offset = i * chunk.length();
        textChunk.text = chunk;
        loaded.chunks.append(textChunk);
    }

    DocumentModel document;
    document.initialize(std::move(loaded));
    const int documentLength = document.length();
    constexpr int fragmentCount = 8000;
    for (int i = 0; i < fragmentCount; ++i) {
        const int offset = 1 + static_cast<int>((static_cast<quint64>(i) * 104729ULL) % (documentLength - 2));
        document.replace(offset, 1, QStringLiteral("A"));
    }
    QVERIFY(document.pieceCount() > fragmentCount);

    quint32 state = 0x9e3779b9U;
    QElapsedTimer timer;
    timer.start();
    constexpr int editCount = 1000;
    for (int i = 0; i < editCount; ++i) {
        state = state * 1664525U + 1013904223U;
        const int offset = 1 + static_cast<int>(state % static_cast<quint32>(documentLength - 2));
        document.replace(offset, 1, QStringLiteral("Z"));
        QCOMPARE(document.text(offset, 1), QStringLiteral("Z"));
    }
    verifyElapsedBelow("fragmented 100MiB random edits", timer.elapsed(), 1000);
    QCOMPARE(document.length(), documentLength);
}

void EditorCoreTests::sustainedRandomEditsInHighlyFragmented100MiBDocumentStayBounded()
{
    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("sustained-random-edit-100MiB.nc");
    loaded.lineStarts.append(0);
    loaded.chunks.reserve(40);
    const QString chunk(1024 * 1024, QLatin1Char('G'));
    for (int i = 0; i < 40; ++i) {
        TextChunk textChunk;
        textChunk.offset = i * chunk.length();
        textChunk.text = chunk;
        loaded.chunks.append(textChunk);
    }

    DocumentModel document;
    document.initialize(std::move(loaded));
    const int documentLength = document.length();
    constexpr int initialEditCount = 20000;
    for (int i = 0; i < initialEditCount; ++i) {
        const int offset = 1 + static_cast<int>((static_cast<quint64>(i) * 104729ULL)
                                                % (documentLength - 2));
        document.replace(offset, 1, QStringLiteral("A"));
    }
    QVERIFY(document.pieceCount() > initialEditCount);

    quint32 randomState = 0x243f6a88U;
    QElapsedTimer timer;
    timer.start();
    constexpr int sustainedEditCount = 20000;
    for (int i = 0; i < sustainedEditCount; ++i) {
        randomState = randomState * 1664525U + 1013904223U;
        const int offset = 1 + static_cast<int>(randomState
                                                % static_cast<quint32>(documentLength - 2));
        document.replace(offset, 1, QStringLiteral("Z"));
        if ((i & 255) == 0) {
            QCOMPARE(document.text(offset, 1), QStringLiteral("Z"));
        }
    }
    verifyElapsedBelow("sustained fragmented 100MiB random edits", timer.elapsed(), 1500);
    QCOMPARE(document.length(), documentLength);
}

void EditorCoreTests::largeChunkedDocumentCoreOperationsStayBounded()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    const int originalLength = loaded.chunks.size() * loaded.chunks.first().text.length();
    const int originalLineCount = loaded.lineStarts.size();
    QVERIFY(originalLength >= 40 * 1024 * 1024);

    QElapsedTimer timer;
    timer.start();
    EditorSession session;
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
    QVERIFY(snapshot.spans.size() <= loaded.chunks.size() + 2);

    timer.restart();
    session.findText(QStringLiteral("G"));
    verifyElapsedBelow("large document limited search", timer.elapsed(), 1000);
    QCOMPARE(session.searchState()->storedCount(), 1000);
    QCOMPARE(session.searchState()->count(), 1001);
    QVERIFY(session.searchState()->isLimited());
    QVERIFY(!session.canReplaceAll());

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
    const int originalLength = loaded.chunks.size() * loaded.chunks.first().text.length();
    const int originalLineCount = loaded.lineStarts.size();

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
    const int originalLength = loaded.chunks.size() * loaded.chunks.first().text.length();
    const int originalLineCount = loaded.lineStarts.size();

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
    loaded.lineStarts.append(0);
    loaded.chunks.reserve(chunkCount);
    for (int i = 0; i < chunkCount; ++i) {
        TextChunk chunk;
        chunk.offset = i * chunkLength;
        chunk.text = chunkText;
        loaded.chunks.append(chunk);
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
    EditorSession session;
    session.initialize(makeLargeChunkedDocument());
    const int documentLength = session.document()->length();
    QVERIFY(documentLength >= 40 * 1024 * 1024);
    session.cursor()->selectAll();

    QElapsedTimer timer;
    timer.start();
    const QString selected = session.selectedSlice().toString();
    verifyElapsedBelow("100MiB selection extraction", timer.elapsed(), 3000);
    QCOMPARE(selected.length(), documentLength);
    QCOMPARE(selected.at(0), QLatin1Char('A'));
    QCOMPARE(selected.at(selected.length() - 1), QLatin1Char('\n'));
}

void EditorCoreTests::largeDocumentRendererPaintsVisibleRangeOnly()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    EditorSession session;
    session.initialize(loaded);

    QImage warmupImage(64, 32, QImage::Format_ARGB32_Premultiplied);
    warmupImage.fill(Qt::transparent);
    session.viewportController()->setViewportSize(QSizeF(warmupImage.width(), warmupImage.height()));
    session.updateVisibleRange();
    paintSession(session, warmupImage);

    QImage image(1024, 768, QImage::Format_ARGB32_Premultiplied);
    session.viewportController()->setViewportSize(QSizeF(image.width(), image.height()));

    const QVector<int> targetLines = {
        0,
        session.document()->lineCount() / 2,
        std::max(0, session.document()->lineCount() - 40)
    };

    for (const int targetLine : targetLines) {
        image.fill(Qt::transparent);
        session.setScroll(0.0, targetLine * session.layoutEngine()->lineHeight());
        session.updateVisibleRange();

        QElapsedTimer timer;
        timer.start();
        paintSession(session, image);
        verifyElapsedBelow("large document visible paint", timer.elapsed(), 250);

        QVERIFY(hasNonBackgroundPixels(image));
        QCOMPARE(session.viewportController()->firstVisibleLine(), targetLine);
        QVERIFY(session.viewportController()->lastVisibleLine() - session.viewportController()->firstVisibleLine() <= 40);
    }
}

void EditorCoreTests::largeDocumentLayoutNavigationStaysBounded()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    EditorSession session;
    session.initialize(loaded);
    session.viewportController()->setViewportSize(QSizeF(1024.0, 768.0));

    SelectionRange wholeDocument;
    wholeDocument.anchor = 0;
    wholeDocument.head = session.document()->length();

    const QVector<int> targetLines = {
        0,
        session.document()->lineCount() / 2,
        std::max(0, session.document()->lineCount() - 40)
    };

    for (const int targetLine : targetLines) {
        session.setScroll(180.0, targetLine * session.layoutEngine()->lineHeight());
        session.updateVisibleRange();

        const int visibleLineCount = session.viewportController()->lastVisibleLine() - session.viewportController()->firstVisibleLine() + 1;
        const int cursorOffset = session.document()->lineStartOffset(targetLine)
            + std::min(12, session.document()->lineLength(targetLine));
        const QPointF point(session.layoutEngine()->gutterWidth(*session.document()) + 160.0, 120.0);

        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < 128; ++i) {
            const QRectF cursor = session.layoutEngine()->cursorRect(cursorOffset, *session.document(), *session.viewportController());
            QVERIFY(cursor.isValid());

            const int offset = session.layoutEngine()->positionAt(point, *session.document(), *session.viewportController());
            const int line = session.document()->lineFromOffset(offset);
            QVERIFY(line >= session.viewportController()->firstVisibleLine());
            QVERIFY(line <= session.viewportController()->lastVisibleLine());

            const QVector<QRectF> rects = session.layoutEngine()->selectionRects(wholeDocument,
                                                                                 *session.document(),
                                                                                 *session.viewportController());
            QVERIFY(rects.size() <= visibleLineCount);
        }
        verifyElapsedBelow("large document layout navigation", timer.elapsed(), 500);
    }
}

void EditorCoreTests::largeDocumentKeyboardNavigationStaysBounded()
{
    EditorSession session;
    session.initialize(makeLargeChunkedDocument());
    session.viewportController()->setViewportSize(QSizeF(1024.0, 760.0));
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

    const int pageLineCount = static_cast<int>(session.viewportController()->viewportSize().height()
                                               / session.layoutEngine()->lineHeight());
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
    session.viewportController()->setViewportSize(QSizeF(320.0, 120.0));
    session.updateVisibleRange();
    session.setMultiSelectMode(true);
    session.setCursorFromPoint(QPointF(100.0, 10.0), false);
    const int anchor = session.cursor()->selection().anchor;

    for (int i = 0; i < 30; ++i) {
        session.updateSelectionFromPoint(QPointF(300.0, 118.0));
    }

    QVERIFY(session.viewportController()->scrollY() > 500.0);
    QVERIFY(session.cursor()->selection().head > anchor);
    QVERIFY(session.cursor()->selection().end() - session.cursor()->selection().start() > 100);
}

void EditorCoreTests::largeDocumentVirtualScrollPositionStaysBounded()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    EditorSession session;
    session.initialize(loaded);
    session.viewportController()->setViewportSize(QSizeF(1024.0, 768.0));
    session.updateVisibleRange();

    QVERIFY(session.verticalScrollSize() > 0.0);
    QVERIFY(session.verticalScrollSize() < 0.01);
    QCOMPARE(session.verticalScrollPosition(), 0.0);
    QVERIFY(session.scrollSummary().startsWith(QStringLiteral("1/")));

    session.setVerticalScrollPosition(0.5);
    QVERIFY(session.verticalScrollPosition() > 0.49);
    QVERIFY(session.verticalScrollPosition() < 0.51);
    const qreal contentHeight = session.document()->lineCount() * session.layoutEngine()->lineHeight();
    const qreal maxScrollY = contentHeight - session.viewportController()->viewportSize().height();
    const int expectedMiddleLine = static_cast<int>((maxScrollY * 0.5) / session.layoutEngine()->lineHeight());
    QVERIFY(qAbs(session.viewportController()->firstVisibleLine() - expectedMiddleLine) <= 4);

    session.setVerticalScrollPosition(2.0);
    QVERIFY(session.verticalScrollPosition() > 0.99);
    QVERIFY(session.viewportController()->lastVisibleLine() >= session.document()->lineCount() - 2);

    session.setVerticalScrollPosition(-1.0);
    QCOMPARE(session.verticalScrollPosition(), 0.0);
    QCOMPARE(session.viewportController()->firstVisibleLine(), 0);
}

void EditorCoreTests::longLineSelectionAndPaintClipToVisibleColumns()
{
    const QString text(2 * 1024 * 1024, QLatin1Char('G'));
    EditorSession session;
    session.initialize(makeDocument(text));

    QImage image(1024, 160, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    session.viewportController()->setViewportSize(QSizeF(image.width(), image.height()));
    session.cursor()->selectAll();
    session.setScroll(900000.0 * session.layoutEngine()->charWidth(), 0.0);

    const QVector<QRectF> rects = session.layoutEngine()->selectionRects(session.cursor()->selection(),
                                                                         *session.document(),
                                                                         *session.viewportController());
    QCOMPARE(rects.size(), 1);
    QVERIFY(rects.first().width() <= image.width());
    QVERIFY(rects.first().right() <= image.width() + session.layoutEngine()->charWidth());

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
    session.viewportController()->setViewportSize(QSizeF(1200.0, 160.0));
    session.updateVisibleRange();

    SelectionRange match;
    match.anchor = 81;
    match.head = 82;
    const QVector<QRectF> rects = session.layoutEngine()->selectionRects(
        match, *session.document(), *session.viewportController());
    QCOMPARE(rects.size(), 1);

    const QFontMetricsF metrics(session.layoutEngine()->editorFont());
    const qreal renderedTextX = session.layoutEngine()->gutterWidth(*session.document())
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
    loaded.lineStarts.append(0);
    loaded.chunks.reserve(chunkCount);
    for (int i = 0; i < chunkCount; ++i) {
        TextChunk chunk;
        chunk.offset = i * chunkLength;
        chunk.text = chunkText;
        loaded.chunks.append(chunk);
    }

    EditorSession session;
    session.initialize(std::move(loaded));
    QCOMPARE(session.document()->length(), documentLength);
    QCOMPARE(session.document()->lineCount(), 1);

    QImage image(1024, 160, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    session.viewportController()->setViewportSize(QSizeF(image.width(), image.height()));

    const int firstVisibleColumn = 35 * 1024 * 1024;
    session.cursor()->selectRange(0, documentLength);
    session.setScroll(firstVisibleColumn * session.layoutEngine()->charWidth(), 0.0);

    QElapsedTimer timer;
    timer.start();
    paintSession(session, image);
    verifyElapsedBelow("100MiB single-line visible paint", timer.elapsed(), 250);
    QVERIFY(hasNonBackgroundPixels(image));

    const qreal gutter = session.layoutEngine()->gutterWidth(*session.document());
    timer.restart();
    session.setCursorFromPoint(
        QPointF(gutter + 5.0 * session.layoutEngine()->charWidth(), 10.0), false);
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
    loaded.lineStarts.append(0);
    loaded.chunks.reserve(40);
    const QString chunk(512 * 1024, QLatin1Char('X'));
    for (int i = 0; i < 40; ++i) {
        TextChunk textChunk;
        textChunk.offset = i * chunk.length();
        textChunk.text = chunk;
        loaded.chunks.append(textChunk);
    }

    EditorSession session;
    session.initialize(std::move(loaded));
    session.viewportController()->setViewportSize(QSizeF(800.0, 600.0));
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
    session.viewportController()->setViewportSize(QSizeF(640.0, 20.0));

    session.setScroll(0.0, session.layoutEngine()->lineHeight());
    session.setHorizontalScrollPosition(1.0);
    QVERIFY(session.viewportController()->scrollX() > 1000.0);

    session.setScroll(session.viewportController()->scrollX(),
                                    3.0 * session.layoutEngine()->lineHeight());
    QCOMPARE(session.viewportController()->firstVisibleLine(), 3);
    QCOMPARE(session.viewportController()->scrollX(), 0.0);
    QCOMPARE(session.horizontalScrollPosition(), 0.0);
    QCOMPARE(session.horizontalScrollSize(), 1.0);
}

void EditorCoreTests::visibleHighlighterTokenizesNcWordsAndComments()
{
    HighlightStore highlights;
    highlights.updateVisibleText(3, 10, QStringLiteral("G54 X1 (HOME)"));
    const QVector<Token> tokens = highlights.tokensForVisibleText(3, 10, QStringLiteral("G54 X1 (HOME)"));

    QCOMPARE(tokens.size(), 3);
    QCOMPARE(tokens.at(0).line, 3);
    QCOMPARE(tokens.at(0).startColumn, 10);
    QCOMPARE(tokens.at(0).length, 3);
    QCOMPARE(tokens.at(1).startColumn, 14);
    QCOMPARE(tokens.at(1).length, 2);
    QCOMPARE(tokens.at(2).startColumn, 17);
    QCOMPARE(tokens.at(2).length, 6);
    QCOMPARE(highlights.cachedLineCount(), 1);
}

void EditorCoreTests::rendererReadsHighlightStoreWithoutPopulatingIt()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("G54 X1\nM30\n")));

    QImage image(640, 240, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    session.viewportController()->setViewportSize(QSizeF(image.width(), image.height()));
    session.updateVisibleRange();
    QCOMPARE(session.highlightStore()->cachedLineCount(), 0);

    QPainter painter(&image);
    RenderContext context;
    context.exposedRect = QRectF(QPointF(0.0, 0.0), image.size());
    context.gutterRect = QRectF(0.0, 0.0, 60.0, image.height());
    context.textClipRect = QRectF(60.0, 0.0, image.width() - 60.0, image.height());
    context.font = session.editorFont();
    session.renderer()->paint(painter, context);
    painter.end();

    QCOMPARE(session.highlightStore()->cachedLineCount(), 0);
    session.prepareVisibleHighlights();
    QVERIFY(session.highlightStore()->cachedLineCount() > 0);
}

void EditorCoreTests::rendererCachesHighlightsForVisibleLinesOnly()
{
    const LoadedDocument loaded = makeLargeChunkedDocument();
    EditorSession session;
    session.initialize(loaded);

    QImage image(1024, 768, QImage::Format_ARGB32_Premultiplied);
    session.viewportController()->setViewportSize(QSizeF(image.width(), image.height()));
    const int targetLines[] = { 0, loaded.lineStarts.size() / 2, loaded.lineStarts.size() - 50 };

    QElapsedTimer timer;
    timer.start();
    for (const int targetLine : targetLines) {
        image.fill(Qt::transparent);
        session.setScroll(0.0, targetLine * session.layoutEngine()->lineHeight());
        session.updateVisibleRange();
        paintSession(session, image);

        const int visibleLineCount = session.viewportController()->lastVisibleLine() - session.viewportController()->firstVisibleLine() + 1;
        QVERIFY(session.highlightStore()->cachedLineCount() > 0);
        QVERIFY(session.highlightStore()->cachedLineCount() <= visibleLineCount);
    }
    verifyElapsedBelow("100MiB visible syntax highlighting at three positions",
                       timer.elapsed(), 1000);
}

void EditorCoreTests::editingInvalidatesVisibleHighlightCache()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("G54 X1\nM30\n")));

    QImage image(640, 240, QImage::Format_ARGB32_Premultiplied);
    session.viewportController()->setViewportSize(QSizeF(image.width(), image.height()));
    image.fill(Qt::transparent);
    session.updateVisibleRange();
    paintSession(session, image);
    const int cachedBeforeEdit = session.highlightStore()->cachedLineCount();
    QVERIFY(cachedBeforeEdit >= 2);

    session.insertText(QStringLiteral("N10 "));
    QCOMPARE(session.highlightStore()->cachedLineCount(), cachedBeforeEdit - 1);

    paintSession(session, image);
    QCOMPARE(session.highlightStore()->cachedLineCount(), cachedBeforeEdit);
    session.insertText(QStringLiteral("\n"));
    QCOMPARE(session.highlightStore()->cachedLineCount(), cachedBeforeEdit - 1);
    QVERIFY(!session.highlightStore()->isLineCached(0));
    QVERIFY(!session.highlightStore()->isLineCached(1));
    QVERIFY(session.highlightStore()->isLineCached(2));

    session.undo();
    QCOMPARE(session.highlightStore()->cachedLineCount(), cachedBeforeEdit - 1);
    QVERIFY(!session.highlightStore()->isLineCached(0));
    QVERIFY(session.highlightStore()->isLineCached(1));
    QVERIFY(!session.highlightStore()->isLineCached(2));
}

void EditorCoreTests::structuralChangesRemapUnaffectedHighlightLinesAndTokens()
{
    HighlightStore highlights;
    for (int line = 100; line < 150; ++line) {
        highlights.updateVisibleText(line, 0, QStringLiteral("G54 X1"));
        const QVector<Token>& tokens =
            highlights.tokensForVisibleText(line, 0, QStringLiteral("G54 X1"));
        QVERIFY(!tokens.isEmpty());
        QCOMPARE(tokens.first().line, line);
    }
    QCOMPARE(highlights.cachedLineCount(), 50);

    ChangeSet changes;
    changes.firstAffectedLine = 110;
    changes.lastAffectedLine = 112;
    changes.lineDelta = -2;
    changes.lineStructureChanged = true;
    highlights.applyChange(changes);

    QCOMPARE(highlights.cachedLineCount(), 47);
    QVERIFY(highlights.isLineCached(109));
    QVERIFY(!highlights.isLineCached(110));
    QVERIFY(highlights.isLineCached(111));
    QVERIFY(highlights.isLineCached(147));
    QVERIFY(!highlights.isLineCached(148));

    const QVector<Token>& shifted =
        highlights.tokensForVisibleText(111, 0, QStringLiteral("G54 X1"));
    QVERIFY(!shifted.isEmpty());
    QCOMPARE(shifted.first().line, 111);
}

void EditorCoreTests::sustainedVisibleHighlightCacheRemappingStaysBounded()
{
    HighlightStore highlights;
    constexpr int visibleLineCount = 64;
    for (int line = 1; line <= visibleLineCount; ++line) {
        highlights.updateVisibleText(line, 0, QStringLiteral("N10 G01 X1 Y2"));
        highlights.tokensForVisibleText(line, 0, QStringLiteral("N10 G01 X1 Y2"));
    }

    ChangeSet changes;
    changes.firstAffectedLine = 0;
    changes.lastAffectedLine = 0;
    changes.lineDelta = 1;
    changes.lineStructureChanged = true;

    QElapsedTimer timer;
    timer.start();
    constexpr int editCount = 100000;
    for (int i = 0; i < editCount; ++i) {
        highlights.applyChange(changes);
    }
    verifyElapsedBelow("sustained visible highlight cache remapping", timer.elapsed(), 1500);

    QCOMPARE(highlights.cachedLineCount(), visibleLineCount);
    QVERIFY(highlights.isLineCached(editCount + 1));
    QVERIFY(highlights.isLineCached(editCount + visibleLineCount));
    const QVector<Token>& shifted = highlights.tokensForVisibleText(
        editCount + visibleLineCount, 0, QStringLiteral("N10 G01 X1 Y2"));
    QCOMPARE(shifted.first().line, editCount + visibleLineCount);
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
    QVERIFY2(loadResult.success, qPrintable(loadResult.errorMessage));
    QCOMPARE(loadResult.document.lineEnding, QStringLiteral("\r\n"));

    DocumentModel document;
    document.initialize(loadResult.document);
    QCOMPARE(document.allText(), QStringLiteral("G54\nG01 X1\nM30\n"));
    QCOMPARE(document.lineCount(), 4);

    TextSnapshot snapshot = document.createSnapshot();
    snapshot.filePath = outputPath;
    const SaveResult saveResult = DocumentIO::saveFileSync(snapshot);
    QVERIFY2(saveResult.success, qPrintable(saveResult.errorMessage));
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
    QVERIFY(result.errorMessage.contains(QStringLiteral("100 MiB")));
}

void EditorCoreTests::sessionRejectsEditAboveMaximumLineCount()
{
    LoadedDocument loaded;
    loaded.displayName = QStringLiteral("maximum-lines.nc");
    loaded.text = QString(EditorLimits::MaximumLineCount - 1, QLatin1Char('\n'));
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
    windowSnapshot.text = QString(1024 * 1024 - 1, QLatin1Char('A'));
    windowSnapshot.text.append(high);
    windowSnapshot.text.append(low);
    windowSnapshot.text.append(QLatin1Char('\n'));

    SaveResult result = DocumentIO::saveFileSync(windowSnapshot);
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QFile windowFile(windowSnapshot.filePath);
    QVERIFY(windowFile.open(QIODevice::ReadOnly));
    const QByteArray windowBytes = windowFile.readAll();
    QCOMPARE(windowBytes.size(), 1024 * 1024 - 1 + emoji.toUtf8().size() + 1);
    QCOMPARE(windowBytes.mid(1024 * 1024 - 1, emoji.toUtf8().size()), emoji.toUtf8());
    QCOMPARE(windowBytes.right(1), QByteArrayLiteral("\n"));

    TextSnapshot spanSnapshot;
    spanSnapshot.filePath = tempDir.filePath(QStringLiteral("surrogate-spans.nc"));
    spanSnapshot.lineEnding = QStringLiteral("\r\n");
    TextSpan first;
    first.offset = 0;
    first.buffer = QStringLiteral("P") + high;
    first.length = first.buffer.length();
    TextSpan second;
    second.offset = first.length;
    second.buffer = QString(low) + QStringLiteral("Q\n");
    second.length = second.buffer.length();
    spanSnapshot.spans << first << second;

    result = DocumentIO::saveFileSync(spanSnapshot);
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QFile spanFile(spanSnapshot.filePath);
    QVERIFY(spanFile.open(QIODevice::ReadOnly));
    QCOMPARE(spanFile.readAll(), QByteArrayLiteral("P") + emoji.toUtf8() + QByteArrayLiteral("Q\r\n"));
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
        QVERIFY2(loaded.success, qPrintable(loaded.errorMessage));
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
        QVERIFY2(saved.success, qPrintable(saved.errorMessage));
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
    QVERIFY2(result.success, qPrintable(result.errorMessage));
    QCOMPARE(result.document.lineEnding, QStringLiteral("\r\n"));
    QCOMPARE(result.document.lineStarts.size(), rowCount + 1);
    QVERIFY(result.document.chunks.size() > 1);

    int expectedOffset = 0;
    for (const TextChunk& chunk : result.document.chunks) {
        QCOMPARE(chunk.offset, expectedOffset);
        QVERIFY(!chunk.text.isEmpty());
        QVERIFY(chunk.text.length() < 2 * 1024 * 1024);
        QVERIFY(!chunk.text.contains(QLatin1Char('\r')));
        expectedOffset += chunk.text.length();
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

    QVERIFY2(loadResult.success, qPrintable(loadResult.errorMessage));
    QVERIFY(loadResult.document.chunks.size() > 1);
    QVERIFY(loadResult.document.text.isEmpty());
    QCOMPARE(loadResult.document.lineEnding, QStringLiteral("\n"));
    QCOMPARE(loadResult.document.lineStarts.size(), rowCount + 1);

    timer.restart();
    EditorSession session;
    session.initialize(loadResult.document);
    verifyElapsedBelow("100MiB session initialize", timer.elapsed(), 5000);

    QCOMPARE(session.document()->length(), expectedLength);
    QCOMPARE(session.document()->lineCount(), rowCount + 1);
    QCOMPARE(session.document()->lineStartOffset(1), row.size());

    QImage image(1024, 768, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    session.viewportController()->setViewportSize(QSizeF(image.width(), image.height()));
    session.setScroll(0.0, (session.document()->lineCount() / 2) * session.layoutEngine()->lineHeight());
    session.updateVisibleRange();

    timer.restart();
    paintSession(session, image);
    verifyElapsedBelow("100MiB visible paint", timer.elapsed(), 250);
    QVERIFY(hasNonBackgroundPixels(image));

    timer.restart();
    session.findText(QStringLiteral("G01"));
    verifyElapsedBelow("100MiB limited search", timer.elapsed(), 1000);
    QCOMPARE(session.searchState()->storedCount(), 1000);
    QCOMPARE(session.searchState()->count(), 1001);
    QVERIFY(session.searchState()->isLimited());
    QVERIFY(!session.canReplaceAll());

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
    QVERIFY2(saveResult.success, qPrintable(saveResult.errorMessage));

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

    AsyncTaskService async;
    DocumentIO io(&async);
    constexpr int operationId = 101;
    bool finished = false;
    LoadResult finalResult;
    qreal highestProgress = 0.0;
    connect(&io, &DocumentIO::loadOperationProgress, this,
            [&highestProgress](int, qreal progress) {
        highestProgress = std::max(highestProgress, progress);
    });
    connect(&io, &DocumentIO::loadOperationFinished, this,
            [&finished, &finalResult](int, const LoadResult& result) {
        finalResult = result;
        finished = true;
    });

    io.loadFileAsync(operationId, filePath);
    QTRY_VERIFY_WITH_TIMEOUT(highestProgress > 0.0, 5000);
    io.cancelOperation(operationId);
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

    AsyncTaskService async;
    DocumentIO io(&async);
    constexpr int operationId = 102;
    bool finished = false;
    SaveResult finalResult;
    connect(&io, &DocumentIO::saveOperationFinished, this,
            [&finished, &finalResult](int, const SaveResult& result) {
        finalResult = result;
        finished = true;
    });

    io.saveFileAsync(operationId, snapshot);
    io.cancelOperation(operationId);
    QTRY_VERIFY_WITH_TIMEOUT(finished, 5000);
    QVERIFY(finalResult.canceled);
    QVERIFY(!finalResult.success);
    QCOMPARE(finalResult.filePath, filePath);
    QVERIFY(finalResult.errorMessage.isEmpty());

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

    document.replace(0, 0, QStringLiteral("A"));
    document.replace(document.length(), 0, QStringLiteral("B"));

    QCOMPARE(document.revision(), 2);
    QVERIFY(document.isDirty());

    document.markSaved(2);
    QCOMPARE(document.savedRevision(), 2);
    QVERIFY(!document.isDirty());

    document.markSaved(1);
    QCOMPARE(document.savedRevision(), 2);
    QVERIFY(!document.isDirty());

    document.replace(document.length(), 0, QStringLiteral("C"));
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

void EditorCoreTests::batchReplaceRebuildsLineIndexOnceAndStaysCorrect()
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

    EditorSession session;
    session.initialize(makeDocument(text));
    session.findText(QStringLiteral("ABC"));

    QCOMPARE(session.searchState()->count(), 1);
    QCOMPARE(session.searchState()->storedCount(), 1);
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

    AsyncTaskService async;
    EditorSession session(&async);
    session.initialize(makeDocument(text));

    session.findText(QStringLiteral("UNMATCHED_LONG_PATTERN"));
    QVERIFY(session.isLoading());
    session.findText(QStringLiteral("TARGET"));

    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QCOMPARE(session.searchState()->count(), 1);
    QCOMPARE(session.searchState()->storedCount(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 0);
    QCOMPARE(session.searchSummary(), QStringLiteral("1/1"));
}

void EditorCoreTests::rapid100MiBSearchesCancelStaleWorkAndApplyLatestResult()
{
    AsyncTaskService async;
    EditorSession session(&async);
    session.initialize(makeLargeChunkedDocument());

    for (int i = 0; i < 24; ++i) {
        session.findText(QStringLiteral("UNMATCHED_PATTERN_%1").arg(i));
    }
    session.findText(QStringLiteral("GGGG"));

    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QCOMPARE(session.searchState()->storedCount(), 1000);
    QCOMPARE(session.searchState()->count(), 1001);
    QVERIFY(session.searchState()->isLimited());
    QVERIFY(!session.canReplaceAll());
    QCOMPARE(session.searchState()->currentMatch().offset, 1);
    QCOMPARE(async.activeTaskCount(), 0);
    QCOMPARE(async.peakTaskCount(), 1);
}

void EditorCoreTests::oversizedSearchQueryIsRejectedBeforeStarting100MiBTask()
{
    AsyncTaskService async;
    EditorSession session(&async);
    session.initialize(makeLargeChunkedDocument());

    const QString oversized(EditorLimits::MaximumSearchQueryLength + 1, QLatin1Char('G'));
    QElapsedTimer timer;
    timer.start();
    session.findText(oversized);
    verifyElapsedBelow("oversized query rejection", timer.elapsed(), 100);

    QVERIFY(!session.isLoading());
    QCOMPARE(session.searchState()->count(), 0);
    QCOMPARE(async.activeTaskCount(), 0);
    QCOMPARE(async.peakTaskCount(), 0);
    QVERIFY(session.searchSummary().contains(QString::number(EditorLimits::MaximumSearchQueryLength)));

    session.findText(QStringLiteral("GGGG"));
    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QCOMPARE(session.searchState()->storedCount(), 1000);
    QCOMPARE(session.searchState()->count(), 1001);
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

    EditorSession session;
    session.initialize(makeChunkedDocument(chunks));
    session.findText(query);

    QCOMPARE(session.searchState()->count(), 1);
    QCOMPARE(session.searchState()->storedCount(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 6);
    QCOMPARE(session.searchState()->currentMatch().length, EditorLimits::MaximumSearchQueryLength);
}

void EditorCoreTests::longSearchQueryAcrossThousandsOf100MiBFragmentsStaysBounded()
{
    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("fragmented-long-query-100MiB.nc");
    loaded.lineStarts.append(0);
    const QString chunk(1024 * 1024, QLatin1Char('G'));
    for (int i = 0; i < 40; ++i) {
        TextChunk textChunk;
        textChunk.offset = i * chunk.length();
        textChunk.text = chunk;
        loaded.chunks.append(textChunk);
    }

    EditorSession session;
    session.initialize(loaded);
    constexpr int queryLength = 8192;
    session.replaceRange(0, 1, QStringLiteral("X"));
    for (int i = 1; i < queryLength; ++i) {
        session.replaceRange(i, 1, QStringLiteral("A"));
    }
    QVERIFY(session.document()->pieceCount() > queryLength);

    QString query(queryLength, QLatin1Char('A'));
    query[0] = QLatin1Char('X');
    QElapsedTimer timer;
    timer.start();
    session.findText(query);
    verifyElapsedBelow("100MiB fragmented long-query search", timer.elapsed(), 5000);

    QCOMPARE(session.searchState()->count(), 1);
    QCOMPARE(session.searchState()->storedCount(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 0);
    QCOMPARE(session.searchState()->currentMatch().length, queryLength);
}

void EditorCoreTests::repeatedSearchesReuseSnapshotWithoutStaleResults()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("G54\nM30\n")));

    session.findText(QStringLiteral("G54"));
    QCOMPARE(session.searchState()->count(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 0);

    session.findText(QStringLiteral("M30"));
    QCOMPARE(session.searchState()->count(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 4);

    session.insertText(QStringLiteral("G54\n"));
    session.findText(QStringLiteral("G54"));
    QCOMPARE(session.searchState()->count(), 2);
}

void EditorCoreTests::searchResultsInvalidateAndRefreshAfterDocumentEdit()
{
    AsyncTaskService async;
    EditorSession session(&async);
    session.initialize(makeDocument(QStringLiteral("G54\nM30\n")));

    session.findText(QStringLiteral("G54"));
    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QCOMPARE(session.searchState()->count(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 0);

    session.cursor()->selectRange(0, 0);
    session.insertText(QStringLiteral("N"));
    QCOMPARE(session.searchState()->count(), 0);
    QVERIFY(!session.canReplaceAll());

    QTest::qWait(220);
    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QCOMPARE(session.searchState()->count(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 1);
    QCOMPARE(async.submittedTaskCount(), 2);
}

void EditorCoreTests::rapid100MiBEditsDebounceSearchRefreshIntoOneTask()
{
    AsyncTaskService async;
    EditorSession session(&async);
    session.initialize(makeLargeChunkedDocument());

    session.findText(QStringLiteral("GGGG"));
    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QCOMPARE(session.searchState()->count(), 1001);
    QCOMPARE(async.submittedTaskCount(), 1);

    session.cursor()->selectRange(0, 0);
    for (int i = 0; i < 50; ++i) {
        session.insertText(QStringLiteral("X"));
    }
    QCOMPARE(session.searchState()->count(), 0);
    QCOMPARE(async.activeTaskCount(), 0);
    QTest::qWait(100);
    QCOMPARE(async.submittedTaskCount(), 1);

    QTest::qWait(120);
    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QCOMPARE(session.searchState()->count(), 1001);
    QCOMPARE(session.searchState()->currentMatch().offset, 51);
    QCOMPARE(async.submittedTaskCount(), 2);
    QCOMPARE(async.peakTaskCount(), 1);
}

void EditorCoreTests::closingSearchStops100MiBRefreshAfterLaterEdits()
{
    AsyncTaskService async;
    EditorSession session(&async);
    session.initialize(makeLargeChunkedDocument());

    session.findText(QStringLiteral("GGGG"));
    QTRY_VERIFY_WITH_TIMEOUT(!session.isLoading(), 5000);
    QCOMPARE(session.searchState()->count(), 1001);
    QCOMPARE(async.submittedTaskCount(), 1);

    session.endSearch();
    QCOMPARE(session.searchState()->count(), 0);
    QVERIFY(!session.isLoading());

    session.cursor()->selectRange(0, 0);
    for (int i = 0; i < 50; ++i) {
        session.insertText(QStringLiteral("X"));
    }
    QTest::qWait(250);

    QCOMPARE(async.submittedTaskCount(), 1);
    QCOMPARE(async.activeTaskCount(), 0);
    QCOMPARE(session.searchState()->count(), 0);
}

void EditorCoreTests::closingSearchCancelsRunning100MiBTask()
{
    AsyncTaskService async;
    EditorSession session(&async);
    session.initialize(makeLargeChunkedDocument());

    const QString absentQuery(32 * 1024, QLatin1Char('Z'));
    session.findText(absentQuery);
    QCOMPARE(async.submittedTaskCount(), 1);
    QCOMPARE(async.activeTaskCount(), 1);

    session.endSearch();
    QVERIFY(!session.isLoading());
    QCOMPARE(session.searchState()->count(), 0);

    QTRY_COMPARE_WITH_TIMEOUT(async.activeTaskCount(), 0, 5000);
    QCOMPARE(session.searchState()->count(), 0);
    QCOMPARE(async.submittedTaskCount(), 1);
}

void EditorCoreTests::searchStopsAtStoredMatchLimitAndDisablesReplaceAll()
{
    QString text;
    text.reserve(3 * 1024);
    for (int i = 0; i < 1200; ++i) {
        text.append(QStringLiteral("G "));
    }

    EditorSession session;
    session.initialize(makeDocument(text));
    session.findText(QStringLiteral("G"));

    QCOMPARE(session.searchState()->storedCount(), 1000);
    QCOMPARE(session.searchState()->count(), 1001);
    QVERIFY(session.searchState()->isLimited());
    QVERIFY(!session.canReplaceAll());
    QVERIFY(session.searchSummary().endsWith(QStringLiteral("+")));

    session.replaceAll(QStringLiteral("G"), QStringLiteral("X"));
    QCOMPARE(session.document()->allText(), text);
}

void EditorCoreTests::limitedSearchFindNextAndReplaceContinuePastStoredMatches()
{
    QString text;
    text.reserve(3 * 1024);
    for (int i = 0; i < 1200; ++i) {
        text.append(QStringLiteral("G "));
    }

    EditorSession session;
    session.initialize(makeDocument(text));
    session.findText(QStringLiteral("G"));

    QCOMPARE(session.searchState()->storedCount(), 1000);
    QVERIFY(session.searchState()->isLimited());
    session.searchState()->setCurrentIndex(session.searchState()->storedCount() - 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 1998);

    session.findNext();
    QCOMPARE(session.searchState()->currentIndex(), 0);
    QCOMPARE(session.searchState()->currentMatch().offset, 2000);
    QVERIFY(session.searchState()->isLimited());
    QVERIFY(!session.canReplaceAll());

    session.findPrevious();
    QCOMPARE(session.searchState()->currentIndex(), 999);
    QCOMPARE(session.searchState()->currentMatch().offset, 1998);
    QVERIFY(session.searchState()->nextPageAvailable());

    session.findPrevious();
    QCOMPARE(session.searchState()->currentIndex(), 998);
    QCOMPARE(session.searchState()->currentMatch().offset, 1996);
    session.findNext();
    QCOMPARE(session.searchState()->currentMatch().offset, 1998);
    session.findNext();
    QCOMPARE(session.searchState()->currentIndex(), 0);
    QCOMPARE(session.searchState()->currentMatch().offset, 2000);

    session.replaceCurrent(QStringLiteral("G"), QStringLiteral("X"));
    QCOMPARE(session.document()->text(2000, 1), QStringLiteral("X"));
    QCOMPARE(session.searchState()->currentIndex(), 0);
    QCOMPARE(session.searchState()->currentMatch().offset, 2002);
    QVERIFY(session.searchState()->isLimited());
    QVERIFY(!session.canReplaceAll());
}

void EditorCoreTests::limitedSearchCanPageBackwardAcrossMultipleBatches()
{
    QString text;
    text.reserve(7 * 1024);
    for (int i = 0; i < 3200; ++i) {
        text.append(QStringLiteral("G "));
    }

    EditorSession session;
    session.initialize(makeDocument(text));
    session.findText(QStringLiteral("G"));

    session.searchState()->setCurrentIndex(999);
    session.findNext();
    QCOMPARE(session.searchState()->currentMatch().offset, 2000);
    session.searchState()->setCurrentIndex(999);
    session.findNext();
    QCOMPARE(session.searchState()->currentMatch().offset, 4000);

    session.findPrevious();
    QCOMPARE(session.searchState()->storedCount(), 1000);
    QCOMPARE(session.searchState()->currentIndex(), 999);
    QCOMPARE(session.searchState()->matches().first().offset, 2000);
    QCOMPARE(session.searchState()->currentMatch().offset, 3998);
    QVERIFY(session.searchState()->previousPageAvailable());
    QVERIFY(session.searchState()->nextPageAvailable());

    session.searchState()->setCurrentIndex(0);
    session.findPrevious();
    QCOMPARE(session.searchState()->matches().first().offset, 0);
    QCOMPARE(session.searchState()->currentMatch().offset, 1998);
    QVERIFY(!session.searchState()->previousPageAvailable());
    QVERIFY(session.searchState()->nextPageAvailable());
    QVERIFY(!session.canReplaceAll());
}

void EditorCoreTests::singleReplaceUpdatesComplete100MiBResultsWithoutRescan()
{
    LoadedDocument loaded;
    loaded.filePath = QStringLiteral("single-replace-incremental-100MiB.nc");
    loaded.lineStarts.append(0);
    loaded.chunks.reserve(40);
    QString chunk(1024 * 1024, QLatin1Char('A'));
    chunk.replace(32, 6, QStringLiteral("NEEDLE"));
    for (int i = 0; i < 40; ++i) {
        TextChunk textChunk;
        textChunk.offset = i * chunk.length();
        textChunk.text = chunk;
        loaded.chunks.append(textChunk);
    }

    EditorSession session;
    session.initialize(std::move(loaded));
    session.findText(QStringLiteral("NEEDLE"));
    QCOMPARE(session.searchState()->count(), 40);
    QCOMPARE(session.searchState()->currentMatch().offset, 32);

    QElapsedTimer timer;
    timer.start();
    session.replaceCurrent(QStringLiteral("NEEDLE"), QStringLiteral("DONE__"));
    verifyElapsedBelow("100MiB incremental single replace", timer.elapsed(), 100);

    QCOMPARE(session.document()->text(32, 6), QStringLiteral("DONE__"));
    QCOMPARE(session.searchState()->count(), 39);
    QCOMPARE(session.searchState()->storedCount(), 39);
    QVERIFY(!session.searchState()->isLimited());
    QCOMPARE(session.searchState()->currentMatch().offset, 1024 * 1024 + 32);
    QVERIFY(session.canReplaceAll());

    timer.restart();
    for (int i = 1; i < 40; ++i) {
        session.replaceCurrent(QStringLiteral("NEEDLE"), QStringLiteral("DONE__"));
    }
    verifyElapsedBelow("100MiB repeated incremental single replace", timer.elapsed(), 250);
    QCOMPARE(session.searchState()->count(), 0);
    QCOMPARE(session.document()->text(39 * 1024 * 1024 + 32, 6),
             QStringLiteral("DONE__"));
}

void EditorCoreTests::singleReplaceFallsBackWhenBoundaryCreatesMatch()
{
    EditorSession session;
    session.initialize(makeDocument(QStringLiteral("abcc")));
    session.findText(QStringLiteral("abc"));
    QCOMPARE(session.searchState()->count(), 1);

    session.replaceCurrent(QStringLiteral("abc"), QStringLiteral("ab"));

    QCOMPARE(session.document()->allText(), QStringLiteral("abc"));
    QCOMPARE(session.searchState()->count(), 1);
    QCOMPARE(session.searchState()->currentMatch().offset, 0);
}

void EditorCoreTests::replaceAllStillWorksAtLimit()
{
    QString text;
    text.reserve(2 * 1024);
    for (int i = 0; i < 1000; ++i) {
        text.append(QStringLiteral("G "));
    }

    EditorSession session;
    session.initialize(makeDocument(text));
    session.findText(QStringLiteral("G"));

    QCOMPARE(session.searchState()->count(), 1000);
    QVERIFY(!session.searchState()->isLimited());
    QVERIFY(session.canReplaceAll());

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
    session->viewportController()->setViewportSize(QSizeF(image.width(), image.height()));
    session->setScroll(
        0.0, (session->document()->lineCount() / 2) * session->layoutEngine()->lineHeight());
    session->updateVisibleRange();
    QElapsedTimer interactionTimer;
    interactionTimer.start();
    paintSession(*session, image);
    verifyElapsedBelow("workspace 100MiB middle paint", interactionTimer.elapsed(), 250);
    QVERIFY(hasNonBackgroundPixels(image));

    session->findText(QStringLiteral("G01"));
    QTRY_VERIFY_WITH_TIMEOUT(!session->isLoading(), 5000);
    QCOMPARE(session->searchState()->storedCount(), 1000);
    QCOMPARE(session->searchState()->count(), 1001);
    QVERIFY(session->searchState()->isLimited());
    QVERIFY(!session->canReplaceAll());
    QVERIFY(session->replaceAllStatus().contains(QStringLiteral("单个替换")));

    interactionTimer.restart();
    session->replaceCurrent(QStringLiteral("G01"), QStringLiteral("G00"));
    verifyElapsedBelow("workspace 100MiB limited single replace",
                       interactionTimer.elapsed(), 250);
    QCOMPARE(session->document()->text(0, 3), QStringLiteral("G00"));
    session->endSearch();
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

    workspace.createNewDocument();
    QCOMPARE(workspace.sessionCount(), 2);
    auto* secondSession = qobject_cast<EditorSession*>(workspace.activeSessionObject());
    QVERIFY(secondSession);
    QCOMPARE(secondSession->fileName(), QStringLiteral("Untitled 2.nc"));
    workspace.saveActiveSessionAs(duplicateNamePath);
    QCOMPARE(errorSpy.count(), 1);
    QVERIFY(!workspace.isLoading());
    QCOMPARE(secondSession->filePath(), QString());
}

void EditorCoreTests::workspaceDirtyCloseRequiresExplicitDecision()
{
    EditorWorkspace workspace;
    QSignalSpy closePromptSpy(&workspace, &EditorWorkspace::closeConfirmationRequested);
    workspace.createNewDocument();
    auto* session = qobject_cast<EditorSession*>(workspace.activeSessionObject());
    QVERIFY(session);
    session->insertText(QStringLiteral("G54\n"));

    workspace.closeSession(0);
    QCOMPARE(workspace.sessionCount(), 1);
    QCOMPARE(closePromptSpy.count(), 1);
    QCOMPARE(closePromptSpy.at(0).at(0).toInt(), 0);
    QCOMPARE(closePromptSpy.at(0).at(1).toString(), QStringLiteral("Untitled 1.nc"));
    QVERIFY(closePromptSpy.at(0).at(2).toBool());

    workspace.discardAndCloseSession(0);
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
    workspace.saveAndCloseSession(0);
    QVERIFY(workspace.isLoading());
    session->insertText(QStringLiteral("N20 "));
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.isLoading(), 5000);
    QCOMPARE(workspace.sessionCount(), 0);
    QFile savedFile(filePath);
    QVERIFY(savedFile.open(QIODevice::ReadOnly));
    QCOMPARE(savedFile.readAll(), QByteArrayLiteral("N10 G54\n"));

    workspace.createNewDocument();
    auto* untitled = qobject_cast<EditorSession*>(workspace.activeSessionObject());
    QVERIFY(untitled);
    untitled->insertText(QStringLiteral("M30\n"));
    const QString newPath = tempDir.filePath(QStringLiteral("new-save-close.nc"));
    workspace.saveSessionAsAndClose(0, newPath);
    QTRY_COMPARE_WITH_TIMEOUT(workspace.sessionCount(), 0, 5000);
    QVERIFY(QFile::exists(newPath));
}

int runArchitectureTests(int argc, char** argv);

int main(int argc, char** argv)
{
    QGuiApplication application(argc, argv);
    QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/consola.ttf"));
    EditorCoreTests coreTests;
    const int coreResult = QTest::qExec(&coreTests, argc, argv);
    char* architectureArguments[] = { argv[0] };
    const int architectureResult = runArchitectureTests(1, architectureArguments);
    return coreResult != 0 || architectureResult != 0;
}

#include "tst_editorcore.moc"
