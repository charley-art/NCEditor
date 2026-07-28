# BigNCFileEditor 架构与调用关系 V18

V18 是当前实现的架构基准。V17 及更早版本继续作为设计演进记录保留。

本版本的主要变化：

- `DocumentModel` 成为文档聚合根并持有 `UndoManager`。
- `WorkspaceTaskManager` 统一调度加载、保存和搜索任务。
- `DocumentIO` 与 `SearchEngine` 是同步、无状态的工作算法。
- `EditorWorkspace` 使用一个 `WorkspaceOperation` 表示完整用户操作。
- 业务层使用 `EditorErrorCode`，界面文案统一由 `EditorErrorUtil` 映射。
- `EditorViewItem` 只监听帧失效和输入法状态变化。

## 1. 总体结构

```mermaid
flowchart TD
    QML["QML"]
    View["EditorViewItem<br/>Qt Quick 输入和绘制适配"]
    Workspace["EditorWorkspace<br/>窗口、文件动作和活动 Session"]
    Tasks["WorkspaceTaskManager<br/>任务生命周期和单线程执行策略"]
    Session["EditorSession<br/>单个编辑视图的交互协调"]
    Document["DocumentModel<br/>文档聚合根"]
    Undo["UndoManager<br/>最多 50 条历史"]
    Rope["PersistentRope<br/>正文和 O(1) 快照"]
    Cursor["EditorCursor<br/>光标和选区状态"]
    Layout["EditorViewLayout<br/>视口、布局和坐标映射"]
    Decorations["TextDecorationStore<br/>语义装饰"]
    SearchState["SearchState<br/>查询和有界结果窗口"]
    Search["SearchEngine<br/>同步搜索算法"]
    IO["DocumentIO<br/>同步分块 IO 算法"]
    Frame["RenderFrame"]
    Renderer["Renderer<br/>纯绘制"]

    QML --> Workspace
    QML --> View
    View --> Session
    Workspace --> Session
    Workspace --> Tasks
    Session --> Tasks

    Workspace -. "提交工作函数" .-> IO
    Session -. "提交工作函数" .-> Search

    Session --> Document
    Session --> Cursor
    Session --> Layout
    Session --> Decorations
    Session --> SearchState

    Document --> Undo
    Document --> Rope
    Layout --> Frame
    Cursor --> Frame
    Decorations --> Frame
    Frame --> View
    View --> Renderer
```

固定依赖规则：

1. TaskManager 不包含或持有 `DocumentIO`、`SearchEngine`、`DocumentModel`。
2. IO 和搜索算法不创建线程、不保存任务 ID、不发完成信号。
3. 谁提交任务，谁校验并处理任务结果。
4. Session 不持有或直接调用 `UndoManager`。
5. Renderer 不访问 Document、Cursor、Search、Layout 或 Session。
6. PersistentRope 不依赖 QObject、视口、字体、任务或业务状态。

## 2. EditorWorkspace

`EditorWorkspace` 负责：

- 管理最多四个 `EditorSession`。
- 保证同一时间只有活动 Session 可以响应编辑输入。
- 执行新建、打开、打开更多、保存和关闭的产品语义。
- 持有唯一的 `EditorClipboard` 和 `WorkspaceTaskManager`。
- 将 Session 错误码转换为状态栏提示。

它不负责：

- 读取或编码文件内容。
- 搜索文本。
- 修改文档正文。
- 保存撤销历史。

### WorkspaceOperation

Workspace 只保存一个操作状态：

```cpp
struct WorkspaceOperation {
    WorkspaceOperationType type;
    Stage stage;
    int operationId;
    int taskId;
    QString requestedFilePath;
    QString taskFilePath;
    QPointer<EditorSession> session;
    qreal progress;
};
```

`type` 表示用户最终意图，`stage` 表示该意图当前处于：

- `AwaitingConfirmation`
- `Loading`
- `Saving`

脏文档的“确认保存 → 保存 → 替换或关闭”始终由同一个
`WorkspaceOperation` 贯穿，不再拼接多个 Pending 结构体或布尔标记。

## 3. WorkspaceTaskManager

TaskManager 是纯执行机制，公开的核心入口是类型化 callable：

```cpp
template<typename Result, typename Function, typename Callback>
int submit(
    WorkspaceTaskType type,
    QObject* owner,
    Function work,
    Callback completion);
```

`TaskContext` 只提供：

```cpp
bool isCanceled() const;
void reportProgress(qreal progress) const;
```

TaskManager 负责：

- 创建任务 ID。
- 保存 owner 的 `QPointer`。
- 管理取消标志和进度。
- 在工作线程执行 `work`。
- 在 GUI 线程执行 `completion`。
- owner 销毁后取消任务并禁止 completion。
- 工作函数真正结束后才释放任务状态。
- 发出通用的 started/progress/finished/rejected/busy 信号。

当前 `QThreadPool::maxThreadCount()` 固定为 1，并拒绝同时提交的第二个
耗时任务。未来调整并发只修改 TaskManager 策略，IO、搜索、Workspace
和 Session 的任务代码不需要改变。

## 4. DocumentIO 与 SearchEngine

`DocumentIO` 是同步算法：

```cpp
LoadResult loadFile(const QString&, TaskContext*);
SaveResult saveFile(const TextSnapshot&, TaskContext*);
```

它按块解码和编码，定期检查取消状态并报告进度。它不是 QObject，
没有线程池、任务表、异步信号或取消映射。

`SearchEngine` 同样是同步算法。它只读取 `TextSnapshot`、搜索参数和
`TaskContext`，返回脱离业务对象的 `SearchResult`。它不移动 Cursor，
不更新 SearchState，不滚动视口，也不执行替换。

## 5. DocumentModel、Command 与 Undo

`DocumentModel` 是正文修改的唯一入口：

```cpp
EditResult execute(EditCommand command);
EditResult undo();
EditResult redo();
bool canUndo() const;
bool canRedo() const;
void clearHistory();
```

`EditCommand` 只记录：

- 被替换的范围和旧文本。
- 插入的新文本。
- 修改前后的选区。
- 连续输入合并类型。
- 修改前后的内容状态 ID。

`UndoManager` 由 DocumentModel 私有持有，只保存和移动 Command。
真正的 Rope 修改始终由 `DocumentModel::applyCommand()` 完成。

编辑调用链：

```text
EditorViewItem / QML
  -> EditorSession 最终命令
  -> 读取 EditorCursor 状态
  -> 构造 EditCommand
  -> DocumentModel::execute()
  -> UndoManager::execute()
  -> DocumentModel::applyCommand()
  -> PersistentRope::replaced()
  -> EditResult
  -> EditorSession::finishEdit()
  -> 更新 Cursor、Layout、SearchState 和帧
```

撤销和恢复调用链：

```text
EditorSession::undo()/redo()
  -> DocumentModel::undo()/redo()
  -> UndoManager::undo()/redo()
  -> DocumentModel::applyCommand()
  -> EditResult
  -> EditorSession::finishEdit()
```

## 6. EditorSession

Session 持有：

- `DocumentModel`
- `EditorCursor`
- `EditorViewLayout`
- `TextDecorationStore`
- `SearchState`
- 当前输入法预编辑状态
- 当前搜索请求和最新待处理请求

Session 负责：

- 将输入动作转换为 Cursor 状态变化或 EditCommand。
- 检查 enabled 和固定操作限制。
- 提交搜索任务并校验 requestId/revision。
- 根据搜索结果更新 SearchState、Cursor、视口和装饰。
- 组装当前帧的 `RenderFrame`。

Session 不持有 UndoManager，不拥有线程池，不管理文件 IO，也不把搜索
结果如何使用的决定交给 SearchEngine。

## 7. 搜索流程

```text
FindReplaceDialog
  -> EditorSession::findText()
  -> 创建 SearchRequest 和 Rope 快照
  -> WorkspaceTaskManager::submit()
  -> SearchEngine::findAll()/findWindow()
  -> SearchResult
  -> EditorSession::handleSearchResult()
  -> 校验 requestId + revision + query
  -> SearchState
  -> EditorCursor / EditorViewLayout / TextDecorationStore
```

一个 Session 最多保留：

- 一个正在运行的搜索。
- 一个最新待处理搜索。

新查询覆盖旧的待处理查询。取消只设置 TaskContext 的取消状态，运行中
任务结束前 TaskManager 仍处于 busy。匹配总数是精确值，缓存窗口最多
保存 1000 项；越过缓存边界时 Session 提交方向搜索任务。

替换不是 SearchEngine 的职责：

```text
SearchState.currentMatch()
  -> EditorSession 校验当前匹配
  -> 构造 EditCommand
  -> DocumentModel::execute()
```

## 8. 布局和渲染

`EditorViewLayout` 负责：

- 字体和行高。
- 视口和滚动状态。
- 可见行和水平可见列。
- offset、行列和视图坐标转换。
- Cursor、选区、搜索和输入法所需的几何数据。
- 有界的可见行布局缓存。

`composeRenderFrame()` 将布局快照、Cursor 状态、装饰和主题配置转换为
只读 `RenderFrame`。Renderer 的公开入口保持：

```cpp
void paint(QPainter&, const RenderFrame&) const;
```

Renderer 只绘制背景、底层装饰、行号、文本、覆盖层和光标。

EditorViewItem 只监听：

```cpp
EditorSession::frameInvalidated();
EditorSession::inputMethodStateChanged();
```

属性通知仍使用 cursor、selection、scroll、dirty、search 等各自信号。
EditorViewItem 不再根据这些业务信号自行推断重绘或输入法更新。

## 9. 错误边界

Document、IO、Session、WorkspaceTaskManager 使用 `EditorErrorCode`。
`LoadResult`、`SaveResult` 和 `EditResult` 不保存用户文案。

```text
底层错误码
  -> EditorSession / EditorWorkspace::errorOccurred(EditorErrorCode)
  -> EditorErrorUtil::toText()
  -> Workspace 状态栏
```

`QFile::errorString()` 等平台细节只进入技术日志。固定用户提示由
`EditorErrorUtil` 统一映射，测试直接比较错误码。

生产源码不得使用 `Q_ASSERT`、`qFatal`、`Q_UNREACHABLE`、
`std::abort` 或 `std::terminate` 维护运行时不变量。

## 10. 固定限制

- C++14、Qt 5.15.1。
- 原始文件最大 100 MiB。
- 解码后正文最大 48 Mi QChars。
- 最大 5,000,000 行。
- Rope 最大 100,000 个节点。
- 单次交互删除量加插入量最大 524,288 QChars。
- 内部剪贴板最大 524,288 QChars。
- Undo/Redo 总计最多 50 条 Command。
- Workspace 最多四个 Session。
- 当前最多一个耗时任务。

ParserService 和 Syntax 装饰结构继续保留，但当前不接入活动渲染链路。
NC 解析、多光标和同一文档多窗口共享不属于当前阶段。

## 11. 架构验证

架构测试固定检查：

- Renderer 不重新依赖业务对象。
- TaskManager 不依赖 DocumentIO、SearchEngine 或 Session。
- DocumentIO 不重新成为 QObject 异步服务。
- Session 不重新持有 UndoManager。
- Workspace 不重新出现两套 Pending 操作状态。
- PersistentRope 不引入 QObject、字体、布局或任务依赖。
- 生产源码不包含进程终止式断言。
