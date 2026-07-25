# Qt 5 大文件编辑器架构说明 v10

## 1. 本版目标

V10 在 V9 存储压缩架构基础上缩短正式编辑链路：

- 删除只做转发的 `TextBuffer`，由 `DocumentModel` 直接维护 `PieceTable` 和 `LineIndex`。
- Session 对外只暴露只读 `const DocumentModel*`，生产构建中的正文修改函数只授权 Command。
- `EditorSession::applyCommand()` 和 `applyHistory()` 成为唯一正式编辑入口。
- `EditorSession::finishEdit()` 集中处理光标、解析、搜索、布局、压缩和重绘。
- Session 不再同时监听 `DocumentModel::changed` 和处理 `EditResult`。
- 删除 `InsertTextCommand`、`DeleteRangeCommand` 和 `ReplaceSelectionCommand`，收敛为带语义工厂的 `ReplaceCommand`。

## 2. 总体结构

```mermaid
flowchart TB
    View["QML / EditorViewItem"] --> Workspace["EditorWorkspace"]
    View --> Session["EditorSession"]

    Workspace --> Gate["WorkspaceTaskGate"]
    Workspace --> Async["AsyncTaskService"]
    Workspace --> Quota["WorkspaceDocumentQuota"]
    Workspace --> IO["DocumentIO"]
    Workspace --> Search["SearchService"]

    Session --> Cursor["EditorCursor"]
    Session --> Layout["EditorViewLayout"]
    Session --> Renderer["Renderer"]
    Session --> History["UndoManager"]
    Session --> Document["DocumentModel"]

    History --> Replace["ReplaceCommand"]
    History --> Multi["MultiReplaceCommand"]
    Replace --> Document
    Multi --> Document
    Document --> Pieces["PieceTable"]
    Document --> Lines["LineIndex"]
```

## 3. 最短正式编辑链路

```text
EditorViewItem
-> EditorSession::insertText/deleteBackward/replaceRange
-> EditorSession::applyCommand
-> UndoManager::execute
-> ReplaceCommand::redo 或 MultiReplaceCommand::redo
-> DocumentModel::replace/replaceWithSlice/replaceRanges
-> PieceTable + LineIndex
-> EditResult
-> EditorSession::finishEdit
```

Undo/Redo 链路：

```text
EditorSession::undo/redo
-> EditorSession::applyHistory
-> UndoManager::undo/redo
-> ReplaceCommand 或 MultiReplaceCommand
-> DocumentModel
-> PieceTable + LineIndex
-> EditorSession::finishEdit
```

## 4. 类职责

### EditorViewItem

只负责 Qt 键鼠、输入法、滚轮和绘制事件适配。它不创建 Command，不修改 Document，也不管理 Undo。

### EditorSession

单窗口的唯一行为调度者。它读取 Cursor 状态、创建 Command、执行操作限制和正文额度检查，并在成功后通过 `finishEdit()` 一次性处理：

- Cursor 夹取和建议选区；
- Parser 可见结果失效；
- 搜索任务取消和结果失效；
- ViewLayout 可见范围；
- 存储压缩建议；
- history、scroll、search 和 repaint 信号。

### UndoManager 与 Command

`UndoManager` 负责命令执行、Undo/Redo 两个栈、连续命令合并和最多 50 条历史限制。

`ReplaceCommand` 表示单区间插入、删除或替换，并通过 `insert()`、`erase()`、`replace()`、`replaceSlice()` 工厂配置合并语义。`MultiReplaceCommand` 表示多区间批量替换。

### DocumentModel

文档唯一一致性边界，直接持有 `PieceTable` 与 `LineIndex`。每次逻辑修改在同一个 UI 线程调用中依次更新两者，然后更新 revision、contentState、dirty 和 ChangeSet。

生产构建中 `replace()`、`replaceWithSlice()`、`replaceRanges()` 和 `replaceRangesWithSlices()` 是私有接口，只授权两个 Command。测试构建提供受控访问以验证底层不变量。

### PieceTable 与 LineIndex

`PieceTable` 管理文本片段、共享存储、Storage Generation 和分块物理压缩。`LineIndex` 管理增量行起点。二者互不依赖，由 `DocumentModel` 保证同步。

## 5. 编辑前后规则

`applyCommand()` 在修改前按固定顺序完成：

```text
Command footprint
-> 1 MiB 单次操作限制
-> 文档长度与 5,000,000 行限制
-> DocumentQuotaLease 正文增长申请
-> 取消过期存储压缩
-> UndoManager::execute
```

`finishEdit()` 只处理已经成功的 `EditResult`。失败操作只发送 `errorOccurred()`，不会改变文档、Cursor、Undo、额度或剪贴板。

## 6. 架构不变量

- 正文修改必须经过 Session、UndoManager 和 Command。
- Session 对外不暴露可变 DocumentModel。
- DocumentModel 是 PieceTable 与 LineIndex 的唯一协调者。
- Session 对一次编辑只执行一条显式完成路径，不依赖 `DocumentModel::changed` 回调完成内部同步。
- Cursor 只保存和修改位置、选区及 preferredColumn，不修改正文。
- Renderer 仍只接收 `RenderContext`。
- PieceTable 仍不依赖 QObject、Session、Undo、线程池或 Workspace。
- 加载、保存、搜索和压缩仍由全局任务门禁与单线程耗时任务池串行化。
- V9 的压缩取消、Document Revision 和 Storage Generation 校验规则保持不变。
