#pragma once

#include "io/DocumentTransfer.h"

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
class EditorClipboard;
class EditCommand;
enum class EditDirection;
enum class SearchDirection;
class EditorCursor;
class EditorViewLayout;
class ParserService;
class QFont;
class SearchState;
class EditorWorkspace;
class UndoManager;
class WorkspaceTaskGate;
class HeavyTaskToken;
class TextDecorationStore;
struct EditorLayoutSnapshot;
struct EditorViewConfig;
struct EditResult;
struct RenderFrame;
struct SearchMatch;
struct SearchResult;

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
    Q_PROPERTY(int replaceAllLimit READ replaceAllLimit CONSTANT)
    Q_PROPERTY(QString replaceAllStatus READ replaceAllStatus NOTIFY searchChanged)
    Q_PROPERTY(qreal verticalScrollPosition READ verticalScrollPosition WRITE setVerticalScrollPosition NOTIFY scrollChanged)
    Q_PROPERTY(qreal verticalScrollSize READ verticalScrollSize NOTIFY scrollChanged)
    Q_PROPERTY(qreal horizontalScrollPosition READ horizontalScrollPosition WRITE setHorizontalScrollPosition NOTIFY scrollChanged)
    Q_PROPERTY(qreal horizontalScrollSize READ horizontalScrollSize NOTIFY scrollChanged)
    Q_PROPERTY(QString scrollSummary READ scrollSummary NOTIFY scrollSummaryChanged)

public:
    EditorSession(AsyncTaskService& async,
                  WorkspaceTaskGate& taskGate,
                  EditorClipboard& clipboard,
                  QObject* parent = nullptr);
#ifdef QT_TESTLIB_LIB
    explicit EditorSession(AsyncTaskService* async = nullptr,
                           QObject* parent = nullptr,
                           WorkspaceTaskGate* taskGate = nullptr,
                           EditorClipboard* clipboard = nullptr);
#endif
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
#ifdef QT_TESTLIB_LIB
    TextDecorationStore* decorationStore();
    SearchState* searchState();
    DocumentModel* mutableDocumentForTests();
    EditorViewLayout* viewLayoutForTests();
    bool canUndo() const;
    bool canRedo() const;
#endif

    RenderFrame buildRenderFrame(const QRectF& exposedRect,
                                 qreal devicePixelRatio);
    QRectF inputMethodCursorRect() const;
    QFont editorFont() const;
    int positionAt(const QPointF& point) const;
    void setViewportSize(const QSizeF& size);
    void updateVisibleRange();
    void prepareVisibleHighlights();

    void insertText(const QString& text);
    void deleteBackward();
    void deleteForward();
#ifdef QT_TESTLIB_LIB
    void replaceRange(int offset, int length, const QString& text);
    void replaceRanges(const QVector<QPair<int, int>>& ranges, const QString& text);
#endif

    void moveCursorPageUp(bool select);
    void moveCursorPageDown(bool select);
    void setCursorFromPoint(const QPointF& point, bool select);
    bool updateSelectionFromPoint(const QPointF& point);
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
    Q_INVOKABLE void paste();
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
    EditorSession(AsyncTaskService* async,
                  WorkspaceTaskGate* taskGate,
                  EditorClipboard* clipboard,
                  QObject* parent);
    void applyCommand(EditCommand command);
    void applyHistory(EditDirection direction);
    void finishEdit(const EditResult& result);
#ifndef QT_TESTLIB_LIB
    void replaceRange(int offset, int length, const QString& text);
    void replaceRanges(const QVector<QPair<int, int>>& ranges,
                       const QString& text);
#endif
    void prepareVisibleHighlights(
        const EditorLayoutSnapshot& layout);
    bool copySelectionToEditorClipboard();
    void ensureCursorVisible();
    void notifyViewportChanged();
    static QString normalizeLineEndings(const QString& text);

    enum class SearchOperation {
        Collect,
        WindowForward,
        WindowBackward
    };

    void startSearch(const QString& query,
                     int preferredOffset,
                     bool selectMatch);
    void startDirectionalSearch(SearchDirection direction);
    void launchSearch(const QString& query,
                      int requestId,
                      int revision,
                      SearchOperation operation,
                      int anchorOffset,
                      int preferredOffset,
                      bool selectMatch);
    void handleSearchResult(const SearchResult& result);
    void cancelSearchTask();
    void scheduleSearchRefresh(int preferredOffset, bool selectMatch);
    void invalidateVisibleSearchDecorations();
    void prepareVisibleSearchDecorations(
        const EditorLayoutSnapshot& layout);
    bool replaceAllAllowed() const;
    void selectSearchMatch();
private:
    static constexpr int MaxReplaceAllMatches = 1000;

    struct PendingSearch {
        QString query;
        int requestId = 0;
        int revision = -1;
        SearchOperation operation = SearchOperation::Collect;
        int anchorOffset = 0;
        int preferredOffset = 0;
        bool selectMatch = false;
        bool valid = false;
    };

    std::unique_ptr<DocumentModel> m_document;
    std::unique_ptr<EditorCursor> m_cursor;
    std::unique_ptr<EditorViewConfig> m_viewConfig;
    std::unique_ptr<EditorViewLayout> m_viewLayout;
    std::unique_ptr<UndoManager> m_undoManager;
    std::unique_ptr<ParserService> m_parserService;
    std::unique_ptr<TextDecorationStore> m_decorationStore;
    std::unique_ptr<SearchState> m_searchState;
    AsyncTaskService* m_async = nullptr;
    WorkspaceTaskGate* m_taskGate = nullptr;
    EditorClipboard* m_clipboard = nullptr;
    std::shared_ptr<HeavyTaskToken> m_searchTaskToken;
    std::shared_ptr<std::atomic_bool> m_searchCancelFlag;
    PendingSearch m_pendingSearch;
    QTimer m_searchRefreshTimer;
    QString m_preeditText;
    QString m_visibleSearchQuery;
    int m_visibleSearchRevision = -1;
    int m_visibleSearchStart = -1;
    int m_visibleSearchEnd = -1;
    int m_refreshPreferredOffset = 0;
    int m_runningSearchSourceOrdinal = -1;
    int m_nextSearchRequestId = 0;
    int m_searchTaskId = -1;
    int m_preeditCursor = 0;
    SearchOperation m_runningSearchOperation = SearchOperation::Collect;
    bool m_multiSelectMode = false;
    bool m_enabled = true;
    bool m_searchTaskRunning = false;
    bool m_refreshSelectMatch = false;
    bool m_runningSearchSelectMatch = false;
    bool m_shuttingDown = false;
    std::atomic_bool m_renderThreadViolationReported{false};
};
