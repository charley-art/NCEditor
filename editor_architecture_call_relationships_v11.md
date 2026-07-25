# Qt 5 大文件编辑器架构说明 v11

## 1. 目标

V11在V10编辑链路基础上继续收敛中间层：

- 删除工作区共享正文额度和Lease链路，改为每个DocumentModel独立执行100 MiB限制。
- 删除SearchService转发层，由EditorSession直接提交SearchEngine任务并处理结果。
- 压缩从完整文档连续分块改为一次一个局部候选。
- 容量拒绝成为DocumentModel修改事务的一部分，Undo/Redo失败时保持历史栈不变。

## 2. 总体结构

```mermaid
flowchart TB
    View["QML / EditorViewItem"] --> Workspace["EditorWorkspace"]
    View --> Session["EditorSession"]
    Workspace --> Gate["WorkspaceTaskGate"]
    Workspace --> Async["AsyncTaskService"]
    Workspace --> IO["DocumentIO"]
    Workspace *-- Session

    Session *-- Document["DocumentModel"]
    Session *-- Cursor["EditorCursor"]
    Session *-- Layout["EditorViewLayout"]
    Session *-- Renderer["Renderer"]
    Session *-- History["UndoManager"]
    Session *-- SearchState["SearchState"]
    Session --> SearchEngine["SearchEngine"]

    History --> Replace["ReplaceCommand"]
    History --> Multi["MultiReplaceCommand"]
    Replace --> Document
    Multi --> Document
    Document *-- Pieces["PieceTable"]
    Document *-- Lines["LineIndex"]
```

`EditorSession *-- DocumentModel`表示独占所有权和读取关系，不表示Session拥有正文修改权限。DocumentModel的正文修改函数是private，只授权ReplaceCommand和MultiReplaceCommand。

## 3. 编辑链路

```text
EditorViewItem
-> EditorSession最终编辑命令
-> EditorSession::applyCommand
-> UndoManager::execute
-> ReplaceCommand::redo / MultiReplaceCommand::redo
-> DocumentModel::replace...
-> 容量、长度和行数检查
-> PieceTable + LineIndex
-> DocumentMutationResult
-> EditResult
-> EditorSession::finishEdit
```

撤销和恢复经过同一DocumentModel修改入口。修改被拒绝时，UndoManager将Command放回原栈，Document、Cursor、Undo/Redo和剪贴板均不变化。

## 4. 类职责

### EditorWorkspace

管理Session集合、活动Session、文件打开保存、WorkspaceTaskGate和AsyncTaskService。它不管理正文容量，不解释搜索结果，也不修改文档。

### EditorSession

单个编辑窗口的行为调度者。它独占DocumentModel、Cursor、ViewLayout、Renderer、UndoManager和SearchState；负责创建Command、执行1 MiB交互限制、组装RenderContext、提交搜索任务和安排后台压缩。它只能读取DocumentModel公开接口，不能直接修改正文。

### DocumentModel

文档一致性边界。它直接持有PieceTable和LineIndex，并在每次正文修改中原子执行范围规范化、100 MiB容量检查、500万行检查、两种底层结构更新以及revision/contentState/dirty更新。

### UndoManager与Command

UndoManager负责执行、Undo/Redo栈、连续命令合并和最多50条历史。Command是DocumentModel正文私有修改接口的唯一调用者。DocumentModel拒绝修改时，历史栈不得移动。

### PieceTable与LineIndex

PieceTable负责文本片段、共享存储、O(1)受管存储累计、碎片判定、局部候选选择和候选提交。LineIndex负责增量行起点。两者不依赖Session、Workspace、QObject或线程池。

### SearchEngine与SearchState

SearchEngine只接收SearchRequest并返回SearchResult，不持有Session或Document。SearchState保存当前Session的查询、匹配列表和当前索引。Session是搜索任务生产者和结果唯一处理者。

## 5. 单文档容量

固定限制为100 MiB，由EditorLimits提供。DocumentModel根据PieceTable累计文本存储、Piece节点、LineIndex和自身元数据估算当前使用量。普通插入使用O(1)累计值，不得遍历完整文档。

DocumentIO在分块解码时渐进估算，超过限制立即终止；DocumentModel初始化后再次按实际结构复核。删除始终允许，其他修改在执行前估算新增存储和索引成本。TextSlice复用当前PieceTable存储时不重复计费。

Undo内容不计入正文100 MiB限制，但单条交互命令最多1 MiB，Undo和Redo合计最多50条。

## 6. 搜索流程

```text
EditorSession::findText
-> WorkspaceTaskGate::tryAcquire(Search)
-> DocumentModel::createSearchSnapshot
-> AsyncTaskService::submit
-> SearchEngine::search
-> EditorSession::handleSearchResult
-> 校验requestId和revision
-> SearchState::applyResult
```

一个Session最多保留一个运行中搜索和一个最新待处理请求。取消只设置原子标记，HeavyTaskToken由工作闭包保留到线程真正结束。

## 7. 局部压缩流程

PieceTable根据Piece密度和浪费存储选择不超过4 Mi个QChar的局部候选。Session空闲定时器取得Compaction Token后只提交该候选；DocumentModel同时校验document revision和storage generation。提交后若仍达到阈值，再延迟安排下一候选。

压缩期间允许编辑。编辑会取消当前任务或使结果因revision不匹配而失效，不会覆盖新正文。

## 8. 架构不变量

- Session独占DocumentModel，但正文修改只能经过Command。
- DocumentModel是PieceTable和LineIndex的唯一一致性协调者。
- 容量、长度和行数检查不得由外部预判。
- Renderer只接收RenderContext。
- Cursor只管理位置、选区和preferredColumn。
- SearchEngine不持有业务对象，不处理搜索结果。
- PieceTable不依赖QObject、Session、Undo、Workspace或AsyncTaskService。
- 加载、保存、搜索和压缩继续通过TaskGate与单线程任务池串行化。
