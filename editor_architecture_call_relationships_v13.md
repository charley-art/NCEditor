# BigNCFileEditor 架构与调用关系 V13

V13 是当前实现的基准文档。V12 及更早版本作为设计演进记录保留。
本版延续持久化 Rope 架构，并将资源保护从不稳定的内存估算收敛为可验证的规模限制。

## 1. 设计目标

- 支持 40 到 50 MiB 常见 NC 文件的流畅编辑、滚动、搜索和保存。
- 所有正文修改可撤销，并统一经过 `EditCommand`。
- 渲染只读取可见区域，不创建与文档总长度成比例的界面对象。
- 文件、文档、单次交互、剪贴板、Rope 碎片和 Undo 历史均有固定上限。
- 编辑器不读取或写入系统剪贴板，避免外部超大数据进入组件。
- 加载、保存和搜索继续服从 Workspace 的唯一耗时任务门禁。

## 2. 总体结构

```mermaid
flowchart TD
    QML["QML: Main / EditorPane"] --> Workspace["EditorWorkspace"]
    QML --> View["EditorViewItem"]

    Workspace --> Clipboard["EditorClipboard"]
    Workspace --> Session["EditorSession"]
    Workspace --> IO["DocumentIO"]
    Workspace --> Async["AsyncTaskService"]
    Workspace --> Gate["WorkspaceTaskGate"]

    View --> Session
    Session --> Cursor["EditorCursor"]
    Session --> Layout["EditorViewLayout"]
    Session --> Renderer["Renderer"]
    Session --> Undo["UndoManager"]
    Session --> SearchState["SearchState"]
    Session --> Parser["ParserService / HighlightStore"]
    Session --> Document["DocumentModel"]
    Session --> Clipboard
    Session --> Async
    Session --> Gate

    Undo --> Command["ReplaceCommand / MultiReplaceCommand"]
    Command --> Document
    Document --> Rope["PersistentRope"]
    Rope --> Snapshot["O(1) Rope Snapshot"]
    Snapshot --> IO
    Snapshot --> Search["SearchEngine"]
```

`PersistentRope` 不依赖 Workspace、Session、Undo、线程或 Qt 信号。业务依赖保持自上而下。

## 3. 核心职责

### EditorWorkspace

- 管理最多四个 `EditorSession` 和唯一活动 Session。
- 处理新建、打开、保存、另存为、关闭和文件重名规则。
- 持有唯一 `EditorClipboard`、`DocumentIO`、`AsyncTaskService` 和 `WorkspaceTaskGate`。
- 创建 Session 时注入内部剪贴板和共享任务服务。
- 耗时任务期间统一禁用 Session 和侧边栏。
- 不解释 Cursor、选区、编辑命令或搜索结果。

### EditorClipboard

- 保存一个 `QString`，生命周期属于 Workspace。
- 最大容量为 524,288 个 `QChar`。
- 新内容超限时拒绝写入，并保留原内容。
- 不使用 `QClipboard`、`QMimeData` 或平台原生剪贴板接口。
- 不保存 `TextSlice`，因此不延长源文档 Rope 节点的生命周期。

### EditorViewItem

- 将 Qt 键盘、鼠标、滚轮和输入法事件转换为 Session 调用。
- 将 `paint()` 转发给 Session。
- 与一个 `EditorSession` 一一对应。
- 不持有正文，不创建 Command，不访问系统剪贴板。

### EditorSession

- 是单个编辑窗口的交互调度者。
- 独占持有 `DocumentModel`、`EditorCursor`、`EditorViewLayout`、`Renderer`、
  `UndoManager`、`SearchState` 和高亮组件。
- 根据 Cursor 状态创建 `ReplaceCommand` 或 `MultiReplaceCommand`。
- 在 `applyCommand()` 和 `applyHistory()` 内检查单次操作限制。
- 复制时将选区物化为有界 `QString` 并写入 `EditorClipboard`。
- 粘贴时只读取 `EditorClipboard`，再走正常 Command 链路。
- 执行完成后统一更新 Cursor、搜索、高亮、布局和重绘状态。
- 不直接调用 `DocumentModel::replace*()`。

### DocumentModel

- 持有唯一 `PersistentRope`，维护路径、编码、换行格式、revision 和 dirty 状态。
- 实现 `TextDocumentReader`，向 Cursor、Layout 和 Parser 提供只读访问。
- 加载时检查字符数、行数和 Rope 节点数。
- 修改时先构造候选 Rope，再检查最终字符数、行数和节点数，最后原子提交。
- 纯删除不受文档增长限制阻挡，但 Session 仍限制单次交互规模。
- 创建 O(1) Rope 快照供搜索和保存使用。
- 不调度线程，不管理 Undo，不估算内存字节数。

### PersistentRope

- 使用不可变隐式 Treap，路径复制后返回新根。
- 目标叶子为 1024 个 `QChar`，最大叶子为 2048 个 `QChar`。
- 节点聚合子树字符数、换行数和节点数。
- 叶子缓存换行符偏移，行列查询不重复扫描整片叶子。
- 快照仅共享不可变根，创建成本为 O(1)。
- `fromChunks(QVector<QString>&&)` 每消费一个源 Chunk 就立即释放该字符串，
  降低加载阶段“解码 Chunk 与 Rope 叶子同时存在”的临时峰值。
- 不提供内存估算或后台全量压缩。

### UndoManager 与 EditCommand

- `ReplaceCommand` 和 `MultiReplaceCommand` 是正文修改的唯一调用者。
- Command 保存被删除内容的 `TextSlice` 和修改前后选区。
- `UndoManager` 只维护 Undo/Redo 分支和最多 50 条 Command。
- 新 Command 提交后清空 Redo，超出数量上限时删除最旧 Undo。
- 不统计或暴露 `undoMemoryBytes` 一类估算值。
- 普通交互产生的单条 Command 在 Session 中限制为 524,288 个
  `QChar` 的删除量与插入量之和。

### EditorViewLayout 与 Renderer

- `EditorViewLayout` 负责视口、滚动、可见行列、坐标转换、光标和选区几何。
- `Renderer` 只执行 `paint(QPainter&, const RenderContext&)`。
- `RenderContext` 只包含当前帧可直接绘制的可见文本和矩形。
- Renderer 不依赖 Document、Cursor、SearchState、HighlightStore 或 Layout。

### SearchEngine 与 SearchState

- `SearchEngine` 是无状态算法，只接收 `SearchRequest` 并返回 `SearchResult`。
- 搜索遍历不可变 Rope 快照，匹配可以跨叶子边界。
- `SearchState` 保存查询、分页匹配、当前索引和任务状态。
- Session 决定如何应用结果、移动 Cursor 或创建替换 Command。

## 4. 固定限制

| 限制 | 数值 | 检查位置 |
| --- | ---: | --- |
| 原始文件 | 100 MiB | `DocumentIO` 读取前 |
| 解码后文档 | 48 Mi QChars | `DocumentIO`、`DocumentModel` |
| 文档行数 | 5,000,000 | `DocumentIO`、`DocumentModel` |
| Rope 节点数 | 100,000 | `DocumentModel` 提交前 |
| 单次交互 | 524,288 QChars | `EditorSession` |
| 内部剪贴板 | 524,288 QChars | `EditorClipboard`、`EditorSession` |
| Undo/Redo 总历史 | 50 Commands | `UndoManager` |
| 搜索查询 | 65,536 QChars | `EditorSession` |
| 单页搜索结果 | 1,000 Matches | `SearchEngine`、`SearchState` |

单次交互按“删除 QChar 数 + 插入 QChar 数”计算。拒绝发生在 Command 执行前，
文档、Cursor、Undo/Redo 和剪贴板保持不变。

这些限制用于阻止无限粘贴、超大替换、超长文档和过度碎片化等确定性风险。
它们不是进程 RSS 承诺，也不尝试推测 STL、Qt 隐式共享或分配器的真实开销。

## 5. 打开文件调用链

```text
QML FileDialog.accepted
  -> EditorWorkspace::openFile(QString)
  -> WorkspaceTaskGate::tryAcquire(Load)
  -> DocumentIO::loadFileAsync()
  -> AsyncTaskService::submitIo()
  -> DocumentIO::loadFile()
     -> 检查 MaximumRawFileBytes
     -> 分块读取和有状态解码
     -> 检查 MaximumDocumentQChars / MaximumLineCount
  -> DocumentIO::loadFinished
  -> EditorWorkspace::onLoadFinished()
  -> EditorSession::EditorSession(..., &m_clipboard)
  -> EditorSession::initialize(LoadedDocument)
  -> DocumentModel::initialize()
  -> PersistentRope::fromChunks(QVector<QString>&&)
     -> 构造当前 Chunk 的 Rope
     -> 释放已消费源 Chunk
  -> DocumentModel 检查字符、行和节点上限
  -> EditorWorkspace::appendSession()
  -> EditorWorkspace::setActiveIndex()
  -> EditorSession::setEnabled(true)
```

失败时不会向 Workspace 插入半成品 Session。任务 Token 在后台完成回调后释放。

## 6. 普通编辑调用链

```text
EditorViewItem::keyPressEvent()
  -> EditorSession::insertText()
  -> EditorCursor::selection()
  -> ReplaceCommand::insert() 或 ReplaceCommand::replace()
  -> EditorSession::applyCommand()
  -> EditCommand::footprint()
  -> EditorLimits::interactiveOperationFits()
  -> UndoManager::execute()
  -> ReplaceCommand::redo()
  -> DocumentModel::replaceFromCommand()
  -> PersistentRope::replaced()
  -> DocumentModel::validateCandidate()
  -> DocumentModel 原子提交新根
  -> EditorSession::finishEdit()
  -> EditorCursor::notifyDocumentChanged()
  -> ParserService::scheduleParse()
  -> SearchState 失效
  -> EditorViewLayout::updateVisibleRange()
  -> EditorSession::repaintRequested()
  -> EditorViewItem::update()
```

批量替换使用同一链路，将 `ReplaceCommand` 换为 `MultiReplaceCommand`。

## 7. 内部复制与粘贴调用链

```text
FloatingActionMenu.copy
  -> EditorSession::copySelection()
  -> EditorSession::copySelectionToEditorClipboard()
  -> 检查 Session enabled、选区和 MaximumClipboardQChars
  -> DocumentModel::text()
  -> EditorClipboard::setText()
```

```text
FloatingActionMenu.paste
  -> EditorSession::paste()
  -> EditorClipboard::text()
  -> EditorLimits::interactiveOperationFits()
  -> EditorSession::insertText()
  -> 正常 EditCommand 调用链
```

复制失败不会覆盖旧剪贴板。剪切只在复制成功后执行删除。源 Session 关闭后，
Workspace 的剪贴板字符串仍然有效。

## 8. 撤销与恢复

```text
EditorSession::undo()
  -> EditorSession::applyHistory(Undo)
  -> UndoManager::nextUndoFootprint()
  -> EditorLimits::interactiveOperationFits()
  -> UndoManager::undo()
  -> ReplaceCommand::undo()
  -> DocumentModel::replaceWithSliceFromCommand()
  -> PersistentRope::replacedWithSlice()
  -> EditorSession::finishEdit()
```

Redo 对称调用 `UndoManager::redo()`。超限历史操作在移动 Undo/Redo 栈之前拒绝。

## 9. 搜索与保存

```text
EditorSession::findText()
  -> PersistentRope::snapshot()
  -> AsyncTaskService::submit()
  -> SearchEngine::search()
  -> Snapshot::forEachChunk()
  -> EditorSession::handleSearchResult()
  -> SearchState::applyResult()
```

```text
EditorWorkspace::saveSession()
  -> EditorSession::createSaveSnapshot()
  -> PersistentRope::snapshot()
  -> DocumentIO::saveFileAsync()
  -> Snapshot::forEachChunk()
  -> 分块编码
  -> QSaveFile::commit()
  -> EditorWorkspace::onSaveFinished()
  -> EditorSession::markSaved()
```

搜索和保存读取固定 revision 的不可变快照，不复制完整正文。

## 10. 已删除职责

- 系统剪贴板集成：删除 `TextSliceMimeData`、`QClipboard` 和原生剪贴板预检。
- 文档内存估算：删除 Rope、DocumentModel、TextSlice 和 Command 的
  `estimatedMemoryBytes()`。
- Undo 字节预算：删除 `undoMemoryBytes`、`redoMemoryBytes` 和命令字节记账。
- Workspace 文档总预算和单 Session 配额：由固定文档规模限制取代。

`TextSlice` 仍然存在，但只用于 Rope 区间共享以及 Command 的撤销数据，不再承担剪贴板职责。

## 11. 后续边界

NC 解析应只依赖 `TextDocumentReader` 或不可变快照，输出 token、诊断和高亮数据。
解析器不能持有 Renderer，也不能通过 Cursor 修改正文。多光标和同一文档多窗口共享仍属于后期任务。
