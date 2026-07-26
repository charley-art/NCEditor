# BigNCFileEditor 架构与调用关系 V12

V12 是当前实现的基准文档。V11 及更早版本保留设计演进记录，但其中
`PieceTable`、`LineIndex`、存储压缩任务和多形态 `TextSnapshot` 已不再属于当前架构。

## 1. 设计目标

- 以尽量少的中间层支持 40 至 50 MiB 常见 NC 文件的流畅编辑。
- 每个文档独立受 100 MiB 受管存储上限约束。
- 打开、保存和搜索使用后台线程；同一时刻只运行一个耗时任务。
- 正文修改必须可撤销，并统一经过 `EditCommand`。
- 渲染只读取可见区域，不随文档总长度创建界面对象。
- 为后期 NC 解析保留只读文档和高亮接口，但本阶段不实现 NC 语义解析。

## 2. 总体结构

```mermaid
flowchart TD
    QML["QML: Main / EditorPane"] --> ViewItem["EditorViewItem"]
    QML --> Workspace["EditorWorkspace"]
    Workspace --> Session["EditorSession (每个窗口一个)"]
    Workspace --> IO["DocumentIO"]
    Workspace --> Async["AsyncTaskService<br/>单线程耗时任务队列"]
    Workspace --> Gate["WorkspaceTaskGate"]

    ViewItem --> Session
    Session --> Cursor["EditorCursor"]
    Session --> Layout["EditorViewLayout"]
    Session --> Renderer["Renderer"]
    Session --> Undo["UndoManager"]
    Session --> SearchState["SearchState"]
    Session --> Parser["ParserService / HighlightStore"]
    Session --> Document["DocumentModel"]
    Session --> Async
    Session --> Gate

    Undo --> Command["EditCommand<br/>ReplaceCommand / MultiReplaceCommand"]
    Command --> Document
    Document --> Rope["PersistentRope"]
    Document --> Snapshot["TextSnapshot<br/>不可变 Rope 根快照"]
    Snapshot --> IO
    Snapshot --> Search["SearchEngine"]
    Async --> Search
```

依赖方向保持自上而下。`PersistentRope` 不依赖 Qt 对象、线程、Session、Undo 或 Workspace。

## 3. 类职责

### EditorWorkspace

- 管理最多四个 `EditorSession` 和唯一活动 Session。
- 管理新建、打开、保存、另存为、关闭及文件重名规则。
- 持有唯一 `DocumentIO`、`AsyncTaskService` 和 `WorkspaceTaskGate`。
- 耗时任务期间禁用所有 Session 和左侧功能栏。
- 不解释光标、选区、编辑命令或搜索结果。

### EditorViewItem

- 将 Qt 键盘、鼠标、滚轮和输入法事件转换为 Session 调用。
- 将 `paint()` 转发给 Session。
- 与一个 `EditorSession` 一一对应。
- 不持有正文，不创建编辑命令，不计算行列和布局。

### EditorSession

- 是单个编辑窗口的交互调度者。
- 独占持有 `DocumentModel`、`EditorCursor`、`EditorViewLayout`、`Renderer`、
  `UndoManager`、`SearchState` 和高亮组件。
- 根据 Cursor 状态构造 `ReplaceCommand` 或 `MultiReplaceCommand`。
- 执行命令后统一完成 Cursor 夹取、搜索失效、可见范围更新和重绘通知。
- 提交异步搜索并处理 `SearchResult`。
- 不直接调用 `DocumentModel::replace*()`；这些修改入口仅对 Command 开放。

### EditorCursor

- 保存 `position`、`anchor` 和上下移动使用的 `preferredColumn`。
- 提供移动、定位、选区建立与清除操作。
- `line/column` 从只读文档即时派生，不重复保存。
- 不修改正文；Session 读取 Cursor 状态后创建 Command。

### DocumentModel

- 持有唯一 `PersistentRope`，并维护路径、编码、换行格式、revision 和 dirty 状态。
- 实现 `TextDocumentReader`，向 Cursor、Layout 和 Parser 提供只读访问。
- 在提交候选 Rope 根之前检查 500 万行和 100 MiB 限制。
- 修改成功后发布一个 `ChangeSet`。
- 创建 O(1) Rope 根快照供搜索和保存使用。
- 不调度线程，不管理 Undo，不处理输入事件。

### PersistentRope

- 使用不可变隐式 Treap；每个节点同时是文本叶子和树节点。
- 目标叶子为 1024 个 `QChar`，最大叶子为 2048 个 `QChar`，降低交互编辑时复制叶文本的成本。
- 叶节点缓存换行符的叶内偏移；行号和行首定位在树内聚合导航后使用二分查找，不重复扫描叶文本。
- 树路径复制复用未修改节点的文本与换行元数据，仅重新计算子树聚合值。
- 节点聚合子树字符数、换行数、节点数和受管内存估算。
- 插入、删除和替换通过路径复制返回新根，旧根保持可读。
- 行号、列号、行首、行尾和区间换行数均从同一棵树计算。
- `Snapshot` 只共享不可变根，创建成本为 O(1)。
- 局部叶子合并发生在 `joinNormalized()`，不存在后台全量压缩。

### UndoManager 与 EditCommand

- `UndoManager` 只管理 Command 历史、Redo 分支和连续输入合并。
- 最多保留 50 条 Command，超出后删除最旧项。
- `ReplaceCommand` 和 `MultiReplaceCommand` 是修改正文的唯一调用者。
- Command 保存 `TextSlice` 和修改前后选区，以便撤销恢复。
- 单条交互 Command 的删除与插入总量不得超过 1 MiB。
- Undo 历史不计入 DocumentModel 的 100 MiB 正文存储上限。

### EditorViewLayout 与 Renderer

- `EditorViewLayout` 负责视口、滚动、可见行列、坐标转换、光标和矩形几何。
- `Renderer` 只执行 `paint(QPainter&, const RenderContext&)`。
- `RenderContext` 只包含当前帧可直接绘制的可见文本和矩形，不包含业务对象指针。
- 文本按等宽 `QChar` 颜色区间直接绘制，避免滚动时为每一行重复构造 `QTextLayout`。
- `EditorViewItem` 使用不透明 FBO 绘制目标，减少连续滚动时 CPU 图像上传开销。
- 二者均不能修改正文或 Cursor。

### SearchEngine 与 SearchState

- `SearchEngine` 是无状态算法，只接收 `SearchRequest` 并返回 `SearchResult`。
- 搜索遍历不可变 Rope 快照的叶子，匹配可以跨叶子边界。
- `SearchState` 保存当前查询、分页匹配、当前索引和搜索状态。
- Session 决定如何使用搜索结果、移动 Cursor 或创建替换 Command。

### DocumentIO

- 以最多 1 MiB 的字节块读取文件并增量解码。
- 加载时只统计行数，不再构造全量行首数组。
- 支持 UTF-8、UTF-8 BOM、UTF-16LE/BE BOM 和 GB18030 回退。
- 内部正文统一为 `QChar` 和 LF；保存时恢复原换行格式。
- 保存直接遍历不可变 Rope 快照，不复制完整正文。

## 4. 打开文件调用链

```text
QML FileDialog.accepted
  -> EditorWorkspace::openFile(QString)
  -> EditorWorkspace::rejectIfBusy()
  -> WorkspaceTaskGate::tryAcquire(Load)
  -> DocumentIO::loadFileAsync()
  -> AsyncTaskService::submitIo()
  -> DocumentIO::loadFile()
  -> DocumentIO::loadFinished
  -> EditorWorkspace::onLoadFinished()
  -> EditorSession::EditorSession()
  -> EditorSession::initialize(LoadedDocument)
  -> DocumentModel::initialize()
  -> PersistentRope::fromChunks()
  -> EditorWorkspace::appendSession()
  -> EditorWorkspace::setActiveIndex()
  -> EditorSession::setEnabled(true)
```

任一步失败都不会向 Workspace 插入半成品 Session。任务 Token 在工作线程完成回调后释放。

## 5. 普通输入调用链

```text
EditorViewItem::keyPressEvent()
  -> EditorSession::insertText()
  -> EditorCursor::selection()
  -> ReplaceCommand::replaceSelection()
  -> EditorSession::applyCommand()
  -> EditCommand::footprint()
  -> UndoManager::execute()
  -> ReplaceCommand::redo()
  -> DocumentModel::replace()
  -> PersistentRope::replaced()
  -> DocumentModel::validateCandidate()
  -> DocumentModel::changed(ChangeSet)
  -> EditorSession::finishEdit()
  -> EditorCursor::notifyDocumentChanged()
  -> ParserService::scheduleParse()
  -> SearchState::invalidateResults()
  -> EditorViewLayout::updateVisibleRange()
  -> EditorSession::repaintRequested()
  -> EditorViewItem::update()
```

批量替换使用相同链路，只把 `ReplaceCommand` 换成 `MultiReplaceCommand`，
把 `DocumentModel::replace()` 换成 `replaceRanges*()`。

## 6. 撤销与恢复

```text
EditorSession::undo()
  -> EditorSession::applyHistory(Undo)
  -> UndoManager::nextUndoFootprint()
  -> UndoManager::undo()
  -> ReplaceCommand::undo()
  -> DocumentModel::replaceWithSlice()
  -> PersistentRope::replacedWithSlice()
  -> EditorSession::finishEdit()
```

Redo 对称调用 `UndoManager::redo()`。超出 1 MiB 的历史操作在调用内部拒绝，
文档、Cursor 和历史索引均不变化。

## 7. 搜索与保存快照

```text
DocumentModel::createSearchSnapshot()
  -> PersistentRope::snapshot()
  -> EditorSession::launchSearch()
  -> AsyncTaskService::submit()
  -> SearchEngine::search()
  -> PersistentRope::Snapshot::forEachChunk()
  -> EditorSession::handleSearchResult()
  -> SearchState::applyResult()
```

```text
EditorWorkspace::saveSession()
  -> EditorSession::createSaveSnapshot()
  -> DocumentModel::createSnapshot()
  -> PersistentRope::snapshot()
  -> DocumentIO::saveFileAsync()
  -> PersistentRope::Snapshot::forEachChunk()
  -> QSaveFile::commit()
  -> EditorWorkspace::onSaveFinished()
  -> EditorSession::markSaved()
```

快照和后续编辑共享未变化节点。保存和搜索看到固定 revision，不需要锁住 Rope。
Workspace 的任务门禁仍会在耗时任务期间禁止新的交互修改。

## 8. 资源与复杂度

- 文档上限：100 MiB，包含活动 Rope 叶子、节点和 DocumentModel 元数据。
- 行数上限：5,000,000。
- 单次交互上限：1 MiB，按 UTF-16 字节计算。
- 多选上限：524,288 个 `QChar`。
- Undo 上限：50 条 Command。
- 原始文件预检查上限：100 MiB。
- Rope 读取和编辑：期望 O(log n + k)，`k` 为实际读取或插入长度。
- 快照：O(1)；快照遍历：O(n)。
- 可见区域渲染：与可见行列规模相关，不与全文长度线性相关。

常见 ASCII/UTF-8 NC 文件解码为 UTF-16 后通常占原始字节数约两倍，
因此 40 至 50 MiB 是 100 MiB 文档预算下的合理工作范围。高比例多字节字符文件
可能占用更少或更多原始字节，但准入最终以内部 Rope 估算为准。

## 9. 已删除的旧职责

- `PieceTable`：由 `PersistentRope` 替代。
- `LineIndex`：行信息合并到 Rope 节点聚合。
- `StorageCompactionCandidate` 和 `EditorSessionStorage`：不再需要。
- `HeavyTaskType::Compaction`：从任务门禁删除。
- `TextSnapshot::text/chunks/spans` 三路表示：收敛为一个 Rope 根快照。
- 加载阶段的全量 `lineStarts`：收敛为行数计数。

## 10. 后续边界

NC 解析应只依赖 `TextDocumentReader` 或不可变快照，输出 token、诊断和高亮数据；
解析器不能持有 Renderer，也不能通过 Cursor 修改正文。多光标和同一文档多窗口共享
仍属于更晚阶段，当前不为它们增加抽象层。
