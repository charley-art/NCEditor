#pragma once

#include "editing/EditResult.h"
#include "io/LoadedDocument.h"
#include "io/TextSnapshot.h"
#include "search/SearchTypes.h"

#include <QObject>
#include <QPair>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QTimer>
#include <QVector>

#include <atomic>
#include <memory>

class AsyncTaskService;
class DocumentModel;
class EditCommand;
enum class EditDirection;
class EditorCursor;
class EditorViewLayout;
class HighlightStore;
class ParserService;
class QFont;
class QPainter;
class Renderer;
class SearchState;
class EditorWorkspace;
class UndoManager;
class WorkspaceTaskGate;
class HeavyTaskToken;
struct RenderContext;
struct EditFootprint;
struct SearchMatch;
struct SearchResult;
struct TextSlice;

class EditorSession : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString fileName READ fileName NOTIFY filePathChanged)
    Q_PROPERTY(QString filePath READ filePath NOTIFY filePathChanged)
    Q_PROPERTY(bool dirty READ isDirty NOTIFY dirtyChanged)
    Q_PROPERTY(bool enabled READ isEnabled NOTIFY interactionEnabledChanged)
    Q_PROPERTY(EditorCursor* cursor READ cursor CONSTANT)
    Q_PROPERTY(bool multiSelectMode READ multiSelectMode WRITE setMultiSelectMode NOTIFY multiSelectModeChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(bool loading READ isLoading NOTIFY loadingChanged)
    Q_PROPERTY(int searchResultCount READ searchResultCount NOTIFY searchChanged)
    Q_PROPERTY(int currentSearchIndex READ currentSearchIndex NOTIFY searchChanged)
    Q_PROPERTY(QString searchSummary READ searchSummary NOTIFY searchChanged)
    Q_PROPERTY(int maximumSearchQueryLength READ maximumSearchQueryLength CONSTANT)
    Q_PROPERTY(bool canReplaceAll READ canReplaceAll NOTIFY searchChanged)
    Q_PROPERTY(int replaceAllLimit READ replaceAllLimit CONSTANT)
    Q_PROPERTY(QString replaceAllStatus READ replaceAllStatus NOTIFY searchChanged)
    Q_PROPERTY(qreal verticalScrollPosition READ verticalScrollPosition WRITE setVerticalScrollPosition NOTIFY scrollChanged)
    Q_PROPERTY(qreal verticalScrollSize READ verticalScrollSize NOTIFY scrollChanged)
    Q_PROPERTY(qreal horizontalScrollPosition READ horizontalScrollPosition WRITE setHorizontalScrollPosition NOTIFY scrollChanged)
    Q_PROPERTY(qreal horizontalScrollSize READ horizontalScrollSize NOTIFY scrollChanged)
    Q_PROPERTY(QString scrollSummary READ scrollSummary NOTIFY scrollSummaryChanged)

public:
    explicit EditorSession(AsyncTaskService* async = nullptr,
                           QObject* parent = nullptr,
                           WorkspaceTaskGate* taskGate = nullptr);
    ~EditorSession() override;

    bool initialize(LoadedDocument loaded);
    void shutdown();

    QString fileName() const;
    QString filePath() const;
    bool isDirty() const;
    void setFilePath(const QString& filePath);
    TextSnapshot createSaveSnapshot() const;
    void markSaved(int savedRevision, int savedContentStateId);

    const DocumentModel* document() const;
    EditorCursor* cursor();
    const EditorCursor* cursor() const;
    Renderer* renderer();
    HighlightStore* highlightStore();
    SearchState* searchState();
#ifdef QT_TESTLIB_LIB
    DocumentModel* mutableDocumentForTests();
    EditorViewLayout* viewportController();
    EditorViewLayout* layoutEngine();
    bool canUndo() const;
    bool canRedo() const;
    bool storageCompactionRunning() const;
#endif

    void render(QPainter* painter, const QRectF& exposedRect, qreal devicePixelRatio);
    QRectF inputMethodCursorRect() const;
    QFont editorFont() const;
    int positionAt(const QPointF& point) const;
    void setViewportSize(const QSizeF& size);
    void updateVisibleRange();
    void prepareVisibleHighlights();

    void insertText(const QString& text);
    void insertSlice(const TextSlice& text);
    void deleteBackward();
    void deleteForward();
    void replaceRange(int offset, int length, const QString& text);
    void replaceRanges(const QVector<QPair<int, int>>& ranges, const QString& text);
    TextSlice selectedSlice() const;

    void moveCursorPageUp(bool select);
    void moveCursorPageDown(bool select);
    void setCursorFromPoint(const QPointF& point, bool select);
    void updateSelectionFromPoint(const QPointF& point);
    void scrollBy(qreal dx, qreal dy);
    void setScroll(qreal x, qreal y);

    void setPreeditText(const QString& text, int cursorPosition);
    void commitInputMethodText(const QString& text,
                               int replacementStart,
                               int replacementLength);
    QString preeditText() const;
    int preeditCursor() const;

    bool multiSelectMode() const;
    void setMultiSelectMode(bool enabled);
    bool hasSelection() const;
    bool isEnabled() const;
    void setEnabled(bool enabled);
    bool isLoading() const;
    int searchResultCount() const;
    int currentSearchIndex() const;
    QString searchSummary() const;
    int maximumSearchQueryLength() const;
    bool canReplaceAll() const;
    int replaceAllLimit() const;
    QString replaceAllStatus() const;
    qreal verticalScrollPosition() const;
    void setVerticalScrollPosition(qreal position);
    qreal verticalScrollSize() const;
    qreal horizontalScrollPosition() const;
    void setHorizontalScrollPosition(qreal position);
    qreal horizontalScrollSize() const;
    QString scrollSummary() const;

    Q_INVOKABLE void copySelection();
    Q_INVOKABLE void cutSelection();
    Q_INVOKABLE void pasteText(const QString& text);
    Q_INVOKABLE void pasteFromClipboard();
    Q_INVOKABLE void deleteSelection();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void findText(const QString& query);
    Q_INVOKABLE void endSearch();
    Q_INVOKABLE void findNext();
    Q_INVOKABLE void findPrevious();
    Q_INVOKABLE void replaceCurrent(const QString& query, const QString& replacement);
    Q_INVOKABLE void replaceAll(const QString& query, const QString& replacement);

signals:
    void repaintRequested();
    void cursorChanged();
    void selectionChanged();
    void scrollChanged();
    void scrollSummaryChanged();
    void dirtyChanged();
    void filePathChanged();
    void multiSelectModeChanged();
    void loadingChanged();
    void searchChanged();
    void historyChanged();
    void interactionEnabledChanged();
    void errorOccurred(const QString& message);

private:
    friend class EditorWorkspace;
    void applyCommand(std::unique_ptr<EditCommand> command);
    void applyHistory(EditDirection direction);
    void finishEdit(const EditResult& result);
    RenderContext buildRenderContext(const QRectF& exposedRect,
                                     qreal devicePixelRatio) const;
    bool copySelectionToClipboard();
    void ensureCursorVisible();
    void notifyViewportChanged();
    static QString normalizeLineEndings(const QString& text);

    void startSearch(const QString& query,
                     int startOffset = 0,
                     int endOffset = -1,
                     bool keepLastMatches = false);
    void launchSearch(const QString& query,
                      int requestId,
                      int revision,
                      int startOffset,
                      int endOffset,
                      bool keepLastMatches);
    void handleSearchResult(const SearchResult& result);
    void cancelSearchTask();
    bool applyIncrementalSearchReplacement(const QString& query,
                                           const QVector<SearchMatch>& previousMatches,
                                           int previousCurrentIndex,
                                           int offset,
                                           int removedLength,
                                           int replacementLength);
    void selectSearchMatch();
    void considerStorageCompaction();
    void scheduleStorageCompaction();
    void startStorageCompaction();
    void cancelStorageCompaction();
    void finishStorageCompaction(bool completed);

private:
    static constexpr int MaxReplaceAllMatches = 1000;

    struct PendingSearch {
        QString query;
        int requestId = 0;
        int revision = -1;
        int startOffset = 0;
        int endOffset = -1;
        bool keepLastMatches = false;
        bool valid = false;
    };

    std::unique_ptr<DocumentModel> m_document;
    std::unique_ptr<EditorCursor> m_cursor;
    std::unique_ptr<EditorViewLayout> m_viewLayout;
    std::unique_ptr<Renderer> m_renderer;
    std::unique_ptr<UndoManager> m_undoManager;
    std::unique_ptr<ParserService> m_parserService;
    std::unique_ptr<HighlightStore> m_highlightStore;
    std::unique_ptr<SearchState> m_searchState;
    AsyncTaskService* m_async = nullptr;
    WorkspaceTaskGate* m_taskGate = nullptr;
    std::shared_ptr<HeavyTaskToken> m_storageCompactionTaskToken;
    std::shared_ptr<std::atomic_bool> m_storageCompactionCancelFlag;
    std::shared_ptr<HeavyTaskToken> m_searchTaskToken;
    std::shared_ptr<std::atomic_bool> m_searchCancelFlag;
    PendingSearch m_pendingSearch;
    QTimer m_storageCompactionTimer;
    QTimer m_searchRefreshTimer;
    TextSnapshot m_cachedSearchSnapshot;
    QString m_preeditText;
    int m_cachedSearchSnapshotRevision = -1;
    int m_nextSearchRequestId = 0;
    int m_searchTaskId = -1;
    int m_preeditCursor = 0;
    bool m_multiSelectMode = false;
    bool m_enabled = true;
    bool m_storageCompactionRunning = false;
    bool m_storageCompactionPending = false;
    bool m_searchTaskRunning = false;
    bool m_shuttingDown = false;
};
