# BigNCFileEditor 架构与调用关系 V14

V14 是当前实现的基准文档。V13 及更早版本保留为设计演进记录。
本版重点是收敛编辑链路、撤销数据和文件任务状态，不改变持久化 Rope、
单活动 Session、唯一耗时任务和固定资源限制等既有原则。

## 1. 总体结构

```mermaid
flowchart TD
    QML["QML / EditorViewItem"] --> Workspace["EditorWorkspace"]
    QML --> Session["EditorSession"]
    Workspace --> Session
    Workspace --> FileTask["PendingFileOperation"]
    Workspace --> IO["DocumentIO"]
    Workspace --> Clipboard["EditorClipboard"]
    Workspace --> Gate["WorkspaceTaskGate"]
    Workspace --> Async["AsyncTaskService"]
    Session --> Cursor["EditorCursor"]
    Session --> Layout["EditorViewLayout"]
    Session --> Renderer["Renderer"]
    Session --> History["UndoManager"]
    Session --> Document["DocumentModel"]
    Session --> SearchState["SearchState"]
    Session --> Parser["ParserService / HighlightStore"]
    History --> Command["EditCommand"]
    History --> Document
    Document --> Rope["PersistentRope"]
    Rope --> Snapshot["O(1) Snapshot"]
    Snapshot --> Search["SearchEngine"]
    Snapshot --> IO
```

依赖方向保持自上而下。`PersistentRope` 不依赖 Qt 信号、Session、Undo、
Workspace 或线程服务。`Renderer` 只依赖可直接绘制的 `RenderContext`。

## 2. 编辑职责

### EditorSession

- 接收视图层的最终用户命令。
- 由 Workspace 以必备引用注入异步服务、任务门禁和内部剪贴板；生产代码不存在依赖缺失的 Session 模式。
- 读取 `EditorCursor` 的位置和选区。
- 在内部检查 Session enabled、交互字符上限和具体操作前置条件。
- 创建值语义 `EditCommand`，交给 `UndoManager`。
- 编辑成功后统一刷新 Cursor、搜索、高亮、布局和重绘状态。
- 不直接调用 Rope，也不直接修改 `DocumentModel` 正文。

### EditCommand

- 是普通值对象，不继承基类，不包含虚函数，不使用 RTTI。
- 保存一组嵌套 `TextChange`：旧位置、旧文本、新位置和新文本。
- 保存编辑前后选区、合并类型和编辑前后 content state id。
- `replace()` 表示插入、删除和单区间替换。
- `replaceAll()` 表示多个互不重叠区间的原子替换。
- 只记录变化，不执行正文修改，不发送信号，不管理历史栈。
- 工厂在物化旧文本前检查 524,288 QChar 上限。

### UndoManager

- 以 `std::deque<EditCommand>` 保存 Undo/Redo 值对象。
- `execute()`、`undo()`、`redo()` 是 DocumentModel 修改入口的唯一调用者。
- 仅在 DocumentModel 成功提交后移动历史栈。
- 新编辑成功后清空 Redo。
- 合并连续普通输入、Backspace 和 Delete，合并后仍不得超过交互上限。
- Undo 与 Redo 总共最多保留 50 条 Command，超出时删除最旧 Undo。

### DocumentModel

- 是正文的唯一修改者，持有唯一 `PersistentRope` 根。
- 对外提供 `TextDocumentReader`、快照、文件元数据和 dirty/revision 状态。
- 私有 `applyCommand()` 先验证当前文本与 Command 记录一致。
- 在临时候选 Rope 上按位置倒序执行整组变化。
- 候选通过字符数、行数和 Rope 节点数检查后才原子替换根。
- 失败不会改变 Rope、revision、content state、Cursor 或 Undo/Redo。
- 成功后只发布一个聚合 `DocumentChange`。

### 文本显示列

- 文档位置、Cursor 和 Command 仍按 UTF-16 `QChar` 偏移，不改变编辑坐标体系。
- `TextDisplay` 将 ASCII 和普通半角字符计为 1 个显示列，将中文等宽字符计为 2 个显示列。
- `PersistentRope` 叶节点和子树缓存显示列总数，按偏移查询显示列无需扫描整条长行。
- `EditorViewLayout` 使用显示列计算光标、鼠标命中、选区、横向滚动和可见文本范围。
- `Renderer` 按显示列放置中文字符，正文与输入法预编辑使用同一套宽度规则。
- 本阶段仍不处理 Emoji、完整字素簇和任意比例字体。

## 3. 核心数据

### DocumentChange

`DocumentChange` 只描述已经提交的文档变化，用于 Parser、缓存失效和视图刷新：

- `offset`
- `removedLength`
- `insertedLength`
- `firstAffectedLine`
- `lastAffectedLine`
- `lineDelta`
- `lineStructureChanged`

它不保存正文，不保存 revision，也不承担撤销职责。

### EditResult

`EditResult` 只包含 `DocumentChange`、修改后的 `SelectionRange`、
`errorMessage` 和 `applied`。历史变化可由成功的 UndoManager 调用直接确定，
不再单独保存 `historyChanged` 或 `hasSuggestedSelection`。

### LoadedDocument

加载结果只有一个正文表示：

```cpp
struct LoadedDocument {
    QString filePath;
    QString displayName;
    QVector<QString> chunks;
    QString encoding;
    QString lineEnding;
};
```

不再同时保存 `text` 和 `chunks`，Chunk 也不保存可由前缀长度推导的 offset。
`DocumentModel::initialize()` 移动 chunks 构造 Rope，并逐步释放源字符串。

### PendingFileOperation

Workspace 同一时间只允许一个文件任务，因此只保存一个：

```cpp
struct PendingFileOperation {
    FileOperationKind kind;
    int operationId;
    QString filePath;
    HeavyTaskToken taskToken;
    QPointer<EditorSession> session;
    SaveCompletionAction completionAction;
    qreal progress;
};
```

Load 不使用 `session` 和保存完成动作；Save 使用这些字段。
单一可选状态代替 `PendingLoad`、`PendingSave` 和两个成员指针。

## 4. 普通编辑调用链

```text
EditorViewItem::keyPressEvent()
  -> EditorSession::insertText()
  -> EditorCursor::snapshot()
  -> EditorLimits::interactiveOperationFits()
  -> EditCommand::replace(DocumentModel const&, ...)
     -> DocumentModel::text() 捕获受限旧文本
  -> EditorSession::applyCommand(EditCommand)
  -> UndoManager::execute(EditCommand, DocumentModel&)
  -> DocumentModel::applyCommand(Redo)
     -> 校验 expected text 和区间
     -> PersistentRope::replaced() 构造候选根
     -> DocumentModel::validateCandidate()
     -> 原子提交 Rope、revision 和 content state
     -> emit changed(DocumentChange)
  -> UndoManager::push()
  -> EditorSession::finishEdit()
  -> EditorCursor::notifyDocumentChanged()
  -> EditorCursor::setSelection()
  -> ParserService::scheduleParse()
  -> SearchState 失效或延迟刷新
  -> EditorViewLayout::updateVisibleRange()
  -> EditorSession::repaintRequested()
```

插入、删除、输入法提交、粘贴、替换当前匹配和全部替换都复用此链路。

## 5. 撤销与恢复

```text
EditorSession::undo()
  -> EditorSession::applyHistory(Undo)
  -> UndoManager::nextUndoOperationQChars()
  -> UndoManager::undo(DocumentModel&)
  -> DocumentModel::applyCommand(Undo, beforeContentStateId)
  -> 成功后 UndoManager 才将 Command 从 Undo 移到 Redo
  -> EditorSession::finishEdit()
```

Redo 使用 Command 中的 `newPosition/newText` 并恢复 `afterContentStateId`。
如果当前文档与 Command 的 expected text 不一致，操作失败且原历史栈保持不变。

## 6. 批量替换

`EditCommand::replaceAll()` 先排序并检查区间不重叠，再计算全部删除量与插入量。
只有总量不超过 524,288 QChar 时才读取旧文本。每个变化同时记录：

- `oldPosition`：原文档坐标。
- `newPosition`：应用前序变化后的坐标。

Redo 按 `oldPosition` 倒序应用，Undo 按 `newPosition` 倒序应用，因此无需
`MultiReplaceCommand`、`TextSlice` 或专用批量恢复接口。

## 7. 文件打开与保存

```text
EditorWorkspace::openFile(QString)
  -> WorkspaceTaskGate::tryAcquire(Load)
  -> EditorWorkspace::startLoad()
  -> DocumentIO::loadFileAsync()
  -> AsyncTaskService
  -> DocumentIO 分块读取、有状态解码和换行归一化
  -> LoadedDocument::chunks
  -> EditorWorkspace::handleLoadFinished()
  -> EditorSession::initialize()
  -> DocumentModel::initialize()
  -> PersistentRope::fromChunks(QVector<QString>&&)
  -> EditorWorkspace::appendSession()
```

保存读取 O(1) Rope 快照并分块编码。`PendingFileOperation` 持有
`HeavyTaskToken`，直到工作线程完成回调后才销毁，取消请求不会提前释放门禁。

## 8. 固定限制

| 限制 | 数值 |
| --- | ---: |
| 原始文件 | 100 MiB |
| 解码后文档 | 48 Mi QChars |
| 文档行数 | 5,000,000 |
| Rope 节点数 | 100,000 |
| 单次交互删除量加插入量 | 524,288 QChars |
| 内部剪贴板 | 524,288 QChars |
| Undo/Redo 总历史 | 50 Commands |
| 搜索查询 | 65,536 QChars |
| 单页搜索结果 | 1,000 Matches |

限制由 `EditorLimits` 的 C++14 固定编译值定义。外部不先查询 canApply，
而是直接调用最终操作；Session、Command 工厂和 DocumentModel 在内部逐层防守。

## 9. 已删除抽象

- `ReplaceCommand`
- `MultiReplaceCommand`
- `TextSlice`
- `TextSliceSpan`
- `ChangeSet`
- `DocumentMutationResult`
- `EditFootprint`
- `PendingFileTask`
- `PendingLoad`
- `PendingSave`
- `TextChunk`

这些类型的职责分别由值语义 `EditCommand`、`DocumentChange`、
`EditResult`、`PendingFileOperation` 和 `QVector<QString>` 承担。

## 10. 后续边界

NC 解析属于后期任务，应只读取 `TextDocumentReader` 或不可变 Rope 快照，
输出 token、诊断和高亮数据。解析器不能直接修改 DocumentModel，也不能持有
Renderer。单窗口多光标和同文档多窗口共享仍不在当前实施范围内。
