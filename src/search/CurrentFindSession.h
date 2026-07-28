#pragma once

#include "editing/EditTypes.h"
#include "search/SearchEngine.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QVector>

class WorkspaceTaskManager;

class FindTarget : public QObject {
    Q_OBJECT

public:
    explicit FindTarget(QObject* parent = nullptr);
    ~FindTarget() override;

    virtual TextSnapshot createFindSnapshot() const = 0;
    virtual int findRevision() const = 0;
    virtual int findAnchorOffset() const = 0;
    virtual bool isFindAvailable() const = 0;

    virtual void updateFindPresentation(
        const QString& query,
        int revision,
        const SearchMatch& currentMatch,
        bool hasCurrentMatch) = 0;
    virtual bool activateFindMatch(
        const SearchMatch& match,
        int expectedRevision) = 0;
    virtual void clearFindPresentation() = 0;

    virtual bool replaceFindMatch(
        const SearchMatch& match,
        int expectedRevision,
        const QString& replacement) = 0;
    virtual bool replaceAllFindMatches(
        const QVector<SearchMatch>& matches,
        int expectedRevision,
        const QString& replacement) = 0;

signals:
    void documentChanged(
        const DocumentChange& change,
        int revision);
    void errorOccurred(EditorErrorCode error);
};

class CurrentFindSession : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ isActive NOTIFY activeChanged)
    Q_PROPERTY(bool loading READ isLoading NOTIFY searchChanged)
    Q_PROPERTY(int searchResultCount READ searchResultCount NOTIFY searchChanged)
    Q_PROPERTY(int currentSearchIndex READ currentSearchIndex NOTIFY searchChanged)
    Q_PROPERTY(QString searchSummary READ searchSummary NOTIFY searchChanged)
    Q_PROPERTY(int maximumSearchQueryLength READ maximumSearchQueryLength CONSTANT)
    Q_PROPERTY(int replaceAllLimit READ replaceAllLimit CONSTANT)
    Q_PROPERTY(QString replaceAllStatus READ replaceAllStatus NOTIFY searchChanged)

public:
    explicit CurrentFindSession(
        WorkspaceTaskManager* taskManager,
        QObject* parent = nullptr);
    ~CurrentFindSession() override;

    bool isActive() const;
    bool isLoading() const;
    int searchResultCount() const;
    int totalMatchCount() const;
    int currentSearchIndex() const;
    QString searchSummary() const;
    int maximumSearchQueryLength() const;
    int replaceAllLimit() const;
    QString replaceAllStatus() const;

    QString query() const;
    int revision() const;
    bool hasCurrentMatch() const;
    SearchMatch currentMatch() const;
    const QVector<SearchMatch>& matches() const;
    int cachedMatchCount() const;
    int cacheFirstOrdinal() const;
    int currentOrdinal() const;
    int cachedIndex() const;
    bool isSearching() const;
    bool hasCompleteMatchSet() const;
#ifdef QT_TESTLIB_LIB
    void setCurrentCachedIndex(int index);
#endif

    bool bindTarget(FindTarget* target);

    Q_INVOKABLE void findText(const QString& query);
    Q_INVOKABLE void end();
    Q_INVOKABLE void findNext();
    Q_INVOKABLE void findPrevious();
    Q_INVOKABLE void replaceCurrent(
        const QString& query,
        const QString& replacement);
    Q_INVOKABLE void replaceAll(
        const QString& query,
        const QString& replacement);

signals:
    void activeChanged();
    void searchChanged();
    void closeRequested();
    void errorOccurred(EditorErrorCode error);

private:
    enum class Phase {
        Idle,
        Waiting,
        Running,
        Canceling
    };

    enum class SearchOperation {
        Collect,
        WindowForward,
        WindowBackward
    };

    struct PendingSearch {
        QString query;
        quint64 generation = 0;
        int revision = -1;
        SearchOperation operation = SearchOperation::Collect;
        int anchorOffset = 0;
        int preferredOffset = 0;
        bool selectMatch = false;
        bool valid = false;
    };

    void resetSearch(bool clearQuery);
    void clearResults();
    void publishPresentation();
    void startSearch(
        const QString& query,
        int preferredOffset,
        bool selectMatch);
    void startDirectionalSearch(SearchDirection direction);
    void launchSearch(const PendingSearch& search);
    void handleSearchResult(
        const SearchResult& result,
        const PendingSearch& completedSearch,
        int sourceOrdinal);
    void cancelSearchTask();
    void scheduleSearchRefresh(
        int preferredOffset,
        bool selectMatch);
    void handleDocumentChanged(
        const DocumentChange& change,
        int revision);
    void handleTargetDestroyed();
    bool resultMatchesCurrentState(
        const SearchResult& result,
        const PendingSearch& completedSearch) const;
    bool applyCollectResult(const SearchResult& result);
#ifndef QT_TESTLIB_LIB
    void setCurrentCachedIndex(int index);
#endif
    bool nextInWindow(bool wrap);
    bool previousInWindow(bool wrap);
    bool replaceAllAllowed() const;
    void activateCurrentMatch();
    int targetRevision() const;

private:
    static constexpr int MaxStoredMatches = 1000;
    static constexpr int SearchRefreshDelayMs = 250;

    WorkspaceTaskManager* m_taskManager = nullptr;
    QPointer<FindTarget> m_target;
    QTimer m_refreshTimer;
    PendingSearch m_pendingSearch;
    QString m_query;
    QVector<SearchMatch> m_matches;
    SearchMatch m_currentMatch;
    quint64 m_generation = 0;
    int m_revision = -1;
    int m_totalMatchCount = 0;
    int m_cacheFirstOrdinal = 0;
    int m_currentOrdinal = -1;
    int m_searchTaskId = -1;
    int m_refreshPreferredOffset = 0;
    int m_documentChangePreferredOffset = 0;
    bool m_refreshSelectMatch = false;
    bool m_documentChangeSelectMatch = false;
    bool m_hasDocumentChangePreference = false;
    bool m_hasCurrentMatch = false;
    bool m_queryTooLong = false;
    bool m_refreshingAfterEdit = false;
    Phase m_phase = Phase::Idle;
};
