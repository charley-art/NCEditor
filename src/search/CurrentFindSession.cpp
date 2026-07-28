#include "search/CurrentFindSession.h"

#include "editing/EditorLimits.h"
#include "tasks/WorkspaceTaskManager.h"

#include <algorithm>

FindTarget::FindTarget(QObject* parent)
    : QObject(parent)
{
}

FindTarget::~FindTarget() = default;

CurrentFindSession::CurrentFindSession(
    WorkspaceTaskManager* taskManager,
    QObject* parent)
    : QObject(parent)
    , m_taskManager(taskManager)
{
    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(SearchRefreshDelayMs);
    connect(&m_refreshTimer, &QTimer::timeout, this, [this]() {
        startSearch(
            m_query,
            m_refreshPreferredOffset,
            m_refreshSelectMatch);
    });
}

CurrentFindSession::~CurrentFindSession()
{
    end();
    if (m_taskManager) {
        m_taskManager->cancelByOwner(this);
    }
}

bool CurrentFindSession::isActive() const
{
    return !m_target.isNull();
}

bool CurrentFindSession::isLoading() const
{
    return isActive()
        && !m_query.isEmpty()
        && !m_queryTooLong
        && m_phase != Phase::Idle;
}

int CurrentFindSession::searchResultCount() const
{
    return m_totalMatchCount;
}

int CurrentFindSession::totalMatchCount() const
{
    return m_totalMatchCount;
}

int CurrentFindSession::currentSearchIndex() const
{
    return m_currentOrdinal;
}

QString CurrentFindSession::searchSummary() const
{
    if (m_queryTooLong) {
        return QStringLiteral("查询过长（上限 %1 个字符）")
            .arg(EditorLimits::MaximumSearchQueryLength);
    }
    if (isLoading()) {
        return m_refreshingAfterEdit
            ? QStringLiteral("更新中...")
            : QStringLiteral("搜索中...");
    }
    if (m_totalMatchCount <= 0) {
        return QStringLiteral("0/0");
    }
    return QStringLiteral("%1/%2")
        .arg(std::max(0, m_currentOrdinal + 1))
        .arg(m_totalMatchCount);
}

int CurrentFindSession::maximumSearchQueryLength() const
{
    return EditorLimits::MaximumSearchQueryLength;
}

int CurrentFindSession::replaceAllLimit() const
{
    return MaxStoredMatches;
}

QString CurrentFindSession::replaceAllStatus() const
{
    if (isLoading()) {
        return QStringLiteral("正在查找，请稍候。");
    }
    if (m_totalMatchCount <= 0) {
        return QString();
    }
    if (!replaceAllAllowed()) {
        return QStringLiteral(
            "匹配数量超过上限 %1，请使用单个替换。")
            .arg(MaxStoredMatches);
    }
    return QStringLiteral("可全部替换 %1 处匹配。")
        .arg(m_totalMatchCount);
}

QString CurrentFindSession::query() const
{
    return m_query;
}

int CurrentFindSession::revision() const
{
    return m_revision;
}

bool CurrentFindSession::hasCurrentMatch() const
{
    return m_hasCurrentMatch;
}

SearchMatch CurrentFindSession::currentMatch() const
{
    return m_hasCurrentMatch
        ? m_currentMatch
        : SearchMatch();
}

const QVector<SearchMatch>& CurrentFindSession::matches() const
{
    return m_matches;
}

int CurrentFindSession::cachedMatchCount() const
{
    return m_matches.size();
}

int CurrentFindSession::cacheFirstOrdinal() const
{
    return m_cacheFirstOrdinal;
}

int CurrentFindSession::currentOrdinal() const
{
    return m_currentOrdinal;
}

bool CurrentFindSession::isSearching() const
{
    return isLoading();
}

bool CurrentFindSession::hasCompleteMatchSet() const
{
    return m_cacheFirstOrdinal == 0
        && m_totalMatchCount == m_matches.size();
}

bool CurrentFindSession::bindTarget(FindTarget* target)
{
    if (m_target == target) {
        return target && target->isFindAvailable();
    }

    if (isActive()) {
        end();
    }
    if (!target || !target->isFindAvailable()) {
        return false;
    }

    m_target = target;
    m_revision = target->findRevision();
    connect(
        target,
        &FindTarget::documentChanged,
        this,
        &CurrentFindSession::handleDocumentChanged);
    connect(
        target,
        &FindTarget::errorOccurred,
        this,
        &CurrentFindSession::errorOccurred);
    connect(
        target,
        &QObject::destroyed,
        this,
        &CurrentFindSession::handleTargetDestroyed);
    emit activeChanged();
    emit searchChanged();
    return true;
}

void CurrentFindSession::findText(const QString& query)
{
    if (!m_target || !m_target->isFindAvailable()) {
        return;
    }
    m_refreshingAfterEdit = false;
    startSearch(query, m_target->findAnchorOffset(), true);
}

void CurrentFindSession::end()
{
    const bool wasActive = isActive();
    FindTarget* oldTarget = m_target.data();

    m_refreshTimer.stop();
    m_pendingSearch.valid = false;
    cancelSearchTask();
    ++m_generation;
    resetSearch(true);
    if (oldTarget) {
        oldTarget->clearFindPresentation();
        disconnect(oldTarget, nullptr, this, nullptr);
    }
    m_target.clear();
    m_revision = -1;
    m_phase = m_searchTaskId >= 0
        ? Phase::Canceling
        : Phase::Idle;

    if (wasActive) {
        emit activeChanged();
        emit closeRequested();
    }
    emit searchChanged();
}

void CurrentFindSession::findNext()
{
    if (!m_target || isLoading() || m_totalMatchCount <= 0) {
        return;
    }
    if (nextInWindow(true)) {
        activateCurrentMatch();
        emit searchChanged();
        return;
    }
    startDirectionalSearch(SearchDirection::Forward);
}

void CurrentFindSession::findPrevious()
{
    if (!m_target || isLoading() || m_totalMatchCount <= 0) {
        return;
    }
    if (previousInWindow(true)) {
        activateCurrentMatch();
        emit searchChanged();
        return;
    }
    startDirectionalSearch(SearchDirection::Backward);
}

void CurrentFindSession::replaceCurrent(
    const QString& query,
    const QString& replacement)
{
    if (!m_target || query.isEmpty()) {
        return;
    }
    if (query != m_query) {
        findText(query);
        return;
    }
    if (isLoading() || !m_hasCurrentMatch
        || m_revision != targetRevision()) {
        return;
    }

    const TextSnapshot snapshot =
        m_target->createFindSnapshot();
    if (snapshot.revision != m_revision
        || !SearchEngine::matchesAt(
            snapshot, query, m_currentMatch.offset)) {
        handleDocumentChanged(
            DocumentChange(),
            targetRevision());
        return;
    }

    m_documentChangePreferredOffset =
        m_currentMatch.offset + replacement.length();
    m_documentChangeSelectMatch = true;
    m_hasDocumentChangePreference = true;
    if (!m_target->replaceFindMatch(
            m_currentMatch,
            m_revision,
            replacement)) {
        m_hasDocumentChangePreference = false;
    }
}

void CurrentFindSession::replaceAll(
    const QString& query,
    const QString& replacement)
{
    if (!m_target || query.isEmpty()) {
        return;
    }
    if (query != m_query) {
        findText(query);
        return;
    }
    if (!replaceAllAllowed()) {
        emit errorOccurred(
            EditorErrorCode::ReplaceAllUnavailable);
        emit searchChanged();
        return;
    }

    m_documentChangePreferredOffset =
        m_target->findAnchorOffset();
    m_documentChangeSelectMatch = false;
    m_hasDocumentChangePreference = true;
    if (!m_target->replaceAllFindMatches(
            m_matches,
            m_revision,
            replacement)) {
        m_hasDocumentChangePreference = false;
    }
}

void CurrentFindSession::resetSearch(bool clearQuery)
{
    clearResults();
    if (clearQuery) {
        m_query.clear();
        m_queryTooLong = false;
        m_refreshingAfterEdit = false;
    }
}

void CurrentFindSession::clearResults()
{
    m_matches.clear();
    m_currentMatch = SearchMatch();
    m_totalMatchCount = 0;
    m_cacheFirstOrdinal = 0;
    m_currentOrdinal = -1;
    m_hasCurrentMatch = false;
}

void CurrentFindSession::publishPresentation()
{
    if (!m_target) {
        return;
    }
    if (m_query.isEmpty() || m_queryTooLong) {
        m_target->clearFindPresentation();
        return;
    }
    m_target->updateFindPresentation(
        m_query,
        m_revision,
        m_currentMatch,
        m_hasCurrentMatch);
}

void CurrentFindSession::startSearch(
    const QString& query,
    int preferredOffset,
    bool selectMatch)
{
    if (!m_target || !m_target->isFindAvailable()) {
        return;
    }

    m_refreshTimer.stop();
    ++m_generation;
    m_query = query;
    m_revision = targetRevision();
    m_queryTooLong =
        query.length()
        > EditorLimits::MaximumSearchQueryLength;
    clearResults();
    publishPresentation();

    if (query.isEmpty() || m_queryTooLong) {
        m_pendingSearch.valid = false;
        cancelSearchTask();
        m_phase = m_searchTaskId >= 0
            ? Phase::Canceling
            : Phase::Idle;
        m_refreshingAfterEdit = false;
        emit searchChanged();
        return;
    }

    PendingSearch search;
    search.query = query;
    search.generation = m_generation;
    search.revision = m_revision;
    search.operation = SearchOperation::Collect;
    search.preferredOffset = preferredOffset;
    search.selectMatch = selectMatch;
    search.valid = true;

    if (m_searchTaskId >= 0) {
        cancelSearchTask();
        m_pendingSearch = search;
        m_phase = Phase::Canceling;
        emit searchChanged();
        return;
    }
    launchSearch(search);
}

void CurrentFindSession::startDirectionalSearch(
    SearchDirection direction)
{
    if (!m_target || m_query.isEmpty()
        || m_queryTooLong || isLoading()) {
        return;
    }

    ++m_generation;
    m_refreshingAfterEdit = false;
    PendingSearch search;
    search.query = m_query;
    search.generation = m_generation;
    search.revision = targetRevision();
    search.operation =
        direction == SearchDirection::Forward
        ? SearchOperation::WindowForward
        : SearchOperation::WindowBackward;
    const SearchMatch current = currentMatch();
    search.anchorOffset = m_hasCurrentMatch
        ? (direction == SearchDirection::Forward
               ? current.offset
                   + std::max(1, current.length)
               : current.offset)
        : m_target->findAnchorOffset();
    search.preferredOffset = search.anchorOffset;
    search.selectMatch = true;
    search.valid = true;
    launchSearch(search);
}

void CurrentFindSession::launchSearch(
    const PendingSearch& search)
{
    if (!m_target
        || search.generation != m_generation
        || search.revision != targetRevision()) {
        m_phase = Phase::Idle;
        emit searchChanged();
        return;
    }

    SearchRequest request;
    request.snapshot = m_target->createFindSnapshot();
    if (request.snapshot.revision != search.revision) {
        handleDocumentChanged(
            DocumentChange(),
            targetRevision());
        return;
    }
    request.query = search.query;
    request.maximumStoredMatches = MaxStoredMatches;
    request.preferredOffset = search.preferredOffset;
    request.startOffset = 0;
    request.endOffset = -1;

    const int sourceOrdinal = m_currentOrdinal;
    m_phase = Phase::Running;
    emit searchChanged();

    if (!m_taskManager) {
        SearchResult result;
        if (search.operation == SearchOperation::Collect) {
            result = SearchEngine::findAll(request);
        } else {
            const SearchDirection direction =
                search.operation
                    == SearchOperation::WindowForward
                ? SearchDirection::Forward
                : SearchDirection::Backward;
            result = SearchEngine::findWindow(
                request,
                direction,
                search.anchorOffset,
                true);
        }
        handleSearchResult(
            result, search, sourceOrdinal);
        return;
    }

    m_searchTaskId =
        m_taskManager->submit<SearchResult>(
            WorkspaceTaskType::Search,
            this,
            [request, search](TaskContext& context) {
                if (search.operation
                    == SearchOperation::Collect) {
                    return SearchEngine::findAll(
                        request, &context);
                }
                const SearchDirection direction =
                    search.operation
                        == SearchOperation::WindowForward
                    ? SearchDirection::Forward
                    : SearchDirection::Backward;
                return SearchEngine::findWindow(
                    request,
                    direction,
                    search.anchorOffset,
                    true,
                    &context);
            },
            [this, search, sourceOrdinal](
                const SearchResult& result) {
                handleSearchResult(
                    result,
                    search,
                    sourceOrdinal);
            });
    if (m_searchTaskId < 0) {
        m_phase = Phase::Idle;
        emit errorOccurred(EditorErrorCode::TaskBusy);
        emit searchChanged();
    }
}

void CurrentFindSession::handleSearchResult(
    const SearchResult& result,
    const PendingSearch& completedSearch,
    int sourceOrdinal)
{
    m_searchTaskId = -1;
    m_phase = Phase::Idle;

    if (m_pendingSearch.valid) {
        const PendingSearch pending = m_pendingSearch;
        m_pendingSearch.valid = false;
        if (m_target
            && pending.generation == m_generation
            && pending.revision == targetRevision()) {
            launchSearch(pending);
            return;
        }
    }

    if (!resultMatchesCurrentState(
            result, completedSearch)) {
        emit searchChanged();
        return;
    }

    bool applied = false;
    if (completedSearch.operation
        == SearchOperation::Collect) {
        applied = applyCollectResult(result);
    } else if (!result.matches.isEmpty()) {
        const bool forward =
            completedSearch.operation
            == SearchOperation::WindowForward;
        const int firstOrdinal = result.wrapped
            ? (forward
                   ? 0
                   : m_totalMatchCount
                       - result.matches.size())
            : (forward
                   ? sourceOrdinal + 1
                   : sourceOrdinal
                       - result.matches.size());
        m_matches = result.matches;
        m_cacheFirstOrdinal =
            std::max(0, firstOrdinal);
        setCurrentCachedIndex(
            forward
                ? 0
                : m_matches.size() - 1);
        applied = true;
    }

    if (applied) {
        m_refreshingAfterEdit = false;
        publishPresentation();
        if (completedSearch.selectMatch) {
            activateCurrentMatch();
        }
    }
    emit searchChanged();
}

void CurrentFindSession::cancelSearchTask()
{
    if (m_taskManager && m_searchTaskId >= 0) {
        m_taskManager->cancel(m_searchTaskId);
    }
}

void CurrentFindSession::scheduleSearchRefresh(
    int preferredOffset,
    bool selectMatch)
{
    if (!m_target
        || m_query.isEmpty()
        || m_queryTooLong) {
        return;
    }
    const TextSnapshot snapshot =
        m_target->createFindSnapshot();
    m_refreshPreferredOffset = std::max(
        0,
        std::min(
            preferredOffset,
            snapshot.content.length()));
    m_refreshSelectMatch = selectMatch;
    m_phase = m_searchTaskId >= 0
        ? Phase::Canceling
        : Phase::Waiting;
    m_refreshTimer.start();
}

void CurrentFindSession::handleDocumentChanged(
    const DocumentChange& change,
    int revision)
{
    Q_UNUSED(change);
    if (!m_target) {
        return;
    }

    const int preferredOffset =
        m_hasDocumentChangePreference
        ? m_documentChangePreferredOffset
        : m_target->findAnchorOffset();
    const bool selectMatch =
        m_hasDocumentChangePreference
        && m_documentChangeSelectMatch;
    m_hasDocumentChangePreference = false;

    m_refreshTimer.stop();
    m_pendingSearch.valid = false;
    cancelSearchTask();
    ++m_generation;
    m_revision = revision;
    clearResults();
    m_refreshingAfterEdit = true;
    publishPresentation();

    if (!m_query.isEmpty() && !m_queryTooLong) {
        scheduleSearchRefresh(
            preferredOffset,
            selectMatch);
    } else {
        m_phase = m_searchTaskId >= 0
            ? Phase::Canceling
            : Phase::Idle;
    }
    emit searchChanged();
}

void CurrentFindSession::handleTargetDestroyed()
{
    m_refreshTimer.stop();
    m_pendingSearch.valid = false;
    cancelSearchTask();
    ++m_generation;
    resetSearch(true);
    m_target.clear();
    m_revision = -1;
    m_phase = m_searchTaskId >= 0
        ? Phase::Canceling
        : Phase::Idle;
    emit activeChanged();
    emit searchChanged();
    emit closeRequested();
}

bool CurrentFindSession::resultMatchesCurrentState(
    const SearchResult& result,
    const PendingSearch& completedSearch) const
{
    return m_target
        && !result.canceled
        && completedSearch.generation == m_generation
        && completedSearch.query == m_query
        && completedSearch.revision == m_revision
        && result.query == m_query
        && result.revision == m_revision
        && targetRevision() == m_revision;
}

bool CurrentFindSession::applyCollectResult(
    const SearchResult& result)
{
    if (result.totalMatchCount < 0) {
        return false;
    }

    m_matches = result.matches;
    m_totalMatchCount = result.totalMatchCount;
    m_cacheFirstOrdinal =
        std::max(0, result.cacheFirstOrdinal);
    if (result.selectedOrdinal >= 0
        && result.selectedOrdinal
            < m_totalMatchCount
        && result.selectedMatch.length > 0) {
        m_currentMatch = result.selectedMatch;
        m_currentOrdinal = result.selectedOrdinal;
        m_hasCurrentMatch = true;
    } else {
        m_currentMatch = SearchMatch();
        m_currentOrdinal = -1;
        m_hasCurrentMatch = false;
    }
    return true;
}

int CurrentFindSession::cachedIndex() const
{
    if (!m_hasCurrentMatch) {
        return -1;
    }
    const int index =
        m_currentOrdinal - m_cacheFirstOrdinal;
    if (index < 0 || index >= m_matches.size()) {
        return -1;
    }
    const SearchMatch& cached = m_matches.at(index);
    return cached.offset == m_currentMatch.offset
            && cached.length == m_currentMatch.length
        ? index
        : -1;
}

void CurrentFindSession::setCurrentCachedIndex(int index)
{
    if (index < 0 || index >= m_matches.size()) {
        m_currentMatch = SearchMatch();
        m_currentOrdinal = -1;
        m_hasCurrentMatch = false;
        return;
    }
    m_currentMatch = m_matches.at(index);
    m_currentOrdinal =
        m_cacheFirstOrdinal + index;
    m_hasCurrentMatch = true;
}

bool CurrentFindSession::nextInWindow(bool wrap)
{
    if (m_matches.isEmpty()) {
        return false;
    }
    const int index = cachedIndex();
    if (index >= 0
        && index + 1 < m_matches.size()) {
        setCurrentCachedIndex(index + 1);
        return true;
    }
    if (wrap && hasCompleteMatchSet()) {
        setCurrentCachedIndex(0);
        return true;
    }
    return false;
}

bool CurrentFindSession::previousInWindow(bool wrap)
{
    if (m_matches.isEmpty()) {
        return false;
    }
    const int index = cachedIndex();
    if (index > 0) {
        setCurrentCachedIndex(index - 1);
        return true;
    }
    if (wrap && hasCompleteMatchSet()) {
        setCurrentCachedIndex(
            m_matches.size() - 1);
        return true;
    }
    return false;
}

bool CurrentFindSession::replaceAllAllowed() const
{
    return m_target
        && !isLoading()
        && m_totalMatchCount > 0
        && m_totalMatchCount <= MaxStoredMatches
        && hasCompleteMatchSet()
        && m_revision == targetRevision();
}

void CurrentFindSession::activateCurrentMatch()
{
    if (!m_target || !m_hasCurrentMatch) {
        return;
    }
    publishPresentation();
    if (!m_target->activateFindMatch(
            m_currentMatch, m_revision)) {
        handleDocumentChanged(
            DocumentChange(),
            targetRevision());
    }
}

int CurrentFindSession::targetRevision() const
{
    return m_target
        ? m_target->findRevision()
        : -1;
}
