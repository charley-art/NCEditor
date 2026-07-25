# Qt 5 大文件编辑器架构说明 v7

## 1. 目标与边界

V7 是当前实现的架构基线。编辑器面向约 100 MiB 的 NC 文本文件，最多同时持有四个 `EditorSession`，但同一时间只有活动 Session 可以接收输入和文档命令。

- 文档位置按 UTF-16 `QChar` 计数，不处理 Emoji 字素簇和可变视觉宽度。
- 文件路径在 C++/QML 边界统一使用 `QString`。
- 支持 UTF-8、UTF-8 BOM、UTF-16LE/BE BOM，以及 UTF-8 探测失败后的 GB18030。
- 工作区受管内存预算固定为 400 MiB。它不是进程 RSS 上限。
- 加载、保存、搜索和压缩最多运行一个。耗时任务期间所有 Session 禁止编辑。
- 菜单触发的单次交互操作上限为 1 MiB，按删除与插入 UTF-16 字节总量计算。
- 本阶段不实现多光标、同文档多窗口共享和完整 NC 语义解析。

## 2. 总体结构

```mermaid
flowchart TB
    QML["QML: Main / WorkspaceView / EditorPane"] --> Workspace["EditorWorkspace"]
    QML --> View["EditorViewItem"]
    Workspace --> Session["EditorSession 0..4"]
    View <-->|"一一对应"| Session

    subgraph Shared["Workspace 共享服务"]
        Gate["WorkspaceTaskGate"]
        Pool["AsyncTaskService: 1 thread"]
        Budget["WorkspaceMemoryBudget: 400 MiB"]
        IO["DocumentIO"]
        Search["SearchService"]
    end

    Workspace --> Gate
    Workspace --> Pool
    Workspace --> Budget
    Workspace --> IO
    Workspace --> Search

    subgraph PerSession["每个 Session 独占"]
        Document["DocumentModel"]
        Cursor["EditorCursor"]
        Layout["EditorViewLayout"]
        Renderer["Renderer"]
        Undo["UndoManager"]
        SearchState["SearchState"]
        Maintenance["StorageMaintenance"]
        Account["MemoryAccount"]
    end

    Session --> Document
    Session --> Cursor
    Session --> Layout
    Session --> Renderer
    Session --> Undo
    Session --> SearchState
    Session --> Maintenance
    Session --> Account
    Budget --> Account

    Undo --> Command["EditCommand"]
    Command --> Document
    Document --> Buffer["TextBuffer"]
    Buffer --> Pieces["PieceTable"]
    Buffer --> Lines["LineIndex"]
    Search --> Engine["SearchEngine"]
```

依赖方向始终从 UI 和用例编排层指向算法与存储层。底层服务只返回结果，不反向决定窗口、光标或界面行为。

## 3. 所有权与职责

### 3.1 EditorWorkspace

`EditorWorkspace` 是工作区组合根和 QML 列表模型：

- 创建、持有和销毁最多四个 `EditorSession`。
- 维护活动 Session，并令且仅令该 Session 在工作区空闲时 `enabled=true`。
- 编排打开、保存、另存和关闭窗口流程。
- 持有唯一的 `WorkspaceTaskGate`、`WorkspaceMemoryBudget`、`AsyncTaskService`、`DocumentIO` 和 `SearchService`。
- 验证文件重名、路径重复、操作编号和异步结果版本。
- 向 QML 暴露统一的 `enabled`，耗时任务期间禁用侧边栏。

它不修改正文，不创建编辑命令，也不解释搜索结果。

### 3.2 EditorSession

`EditorSession` 是单个编辑窗口的组合根与用例编排者：

- 独占 `DocumentModel`、`EditorCursor`、`EditorViewLayout`、`Renderer`、`UndoManager` 和 `SearchState`。
- 向 QML 提供复制、剪切、粘贴、删除、撤销、恢复、查找和替换等最终命令。
- 在方法内部完成 `enabled`、1 MiB、文档长度、任务和内存准入检查。
- 读取 Cursor 状态创建 `EditCommand`，通过 `UndoManager` 执行。
- 处理 `EditResult`，再调用 Cursor 更新位置和选区，并使搜索、高亮和绘制失效。
- 组装只含当前帧数据的 `RenderContext`。
- 提交搜索并验证 request id 与 document revision，随后自行决定如何选择和显示结果。

外部不需要也不能先调用 `canApply...`。拒绝操作时 Session 保证 Document、Undo、Cursor 和剪贴板不发生部分变化。

### 3.3 EditorCursor

`EditorCursor` 绑定只读 `TextDocumentReader`，维护 position、anchor 和上下移动所需的 preferred column。

- 所有光标与选区变化必须通过 Cursor 方法完成。
- `line` 和 `column` 是按当前文档派生的只读值，不重复保存。
- Cursor 不修改文档，不创建 Command，不控制滚动。
- 文档变化后 `notifyDocumentChanged()` 夹取 offset，并无条件通知位置派生值刷新。

Cursor 方法返回 `void`，变化通过 `positionChanged`、`selectionChanged`、`locationChanged` 和 `changed` 发布。

### 3.4 EditorViewLayout

`EditorViewLayout` 合并原 `LayoutEngine` 与 `ViewportController`：

- 保存字体度量、视口尺寸、滚动位置和可见行列。
- 计算内容尺寸、滚动条比例、point/offset 转换、光标矩形和选区矩形。
- 只依赖 `TextDocumentReader`，不绘制、不处理输入、不修改 Document 或 Cursor。
- 选区使用半开区间 `[start, end)`；只有实际选中过行尾换行符才生成换行标记矩形。

### 3.5 Renderer 与 RenderContext

`Renderer` 只有一个职责：

```cpp
void Renderer::paint(QPainter& painter, const RenderContext& context) const;
```

`RenderContext` 拥有可直接绘制的可见行文本、坐标、颜色区间、当前行、搜索矩形、选区矩形、光标、输入法预编辑、字体、裁剪区和主题色。它不保存 `DocumentModel*`、`EditorCursor*`、`SearchState*` 或布局对象引用。

因此 Renderer 不能读取业务对象，也不能触发搜索、布局、编辑或导航。Context 的文本规模只随可见区域增长。

### 3.6 DocumentModel 与存储基石

`DocumentModel` 是正文和文档元数据的一致性边界。正文存储由以下对象构成：

- `TextBuffer`：协调 PieceTable 与 LineIndex 的一致更新，提供切片、快照和范围替换。
- `PieceTable`：管理原始缓冲、追加缓冲和 piece 描述，局部编辑不复制全文。
- `LineIndex`：维护行起始 offset，增量完成 offset、line 和 column 映射。

用户编辑只能由 `EditCommand` 调用 Document 的修改入口。加载采纳与存储维护是受控的系统入口。

### 3.7 Command 与 UndoManager

`EditCommand` 描述一次可撤销正文变化，保存 redo/undo 所需的 `TextSlice`、范围和 Cursor 建议，但不直接修改 Cursor。

`UndoManager` 位于 Session 内部，负责执行 Command、维护 undo/redo 栈，并提供下一次历史操作的 `EditFootprint`。连续输入合并到 1 MiB 后开始新 Command。共享预算不足时，Session 先清 Redo，再裁剪最旧 Undo 后重试一次。

UndoManager 不再拥有默认 256 MiB 配额，也不存在 512 MiB 超大 Command 特例。真正的准入由 Workspace 共享预算和 Session 交互上限共同决定。

### 3.8 SearchService 与 SearchState

`SearchService` 是无状态工具服务，使用 `SearchEngine` 遍历共享 `TextSnapshot`，只返回 `SearchResult`。它不知道 Cursor、Viewport、QML 或替换行为。

`SearchState` 只保存某个 Session 的查询、匹配列表、当前索引、分页和 revision。`EditorSession` 是结果解释者：验证异步结果、写入 SearchState、选择当前匹配，并在替换时创建编辑 Command。

## 4. 关键调用链

### 4.1 打开文件

```text
QML SideActionBar
-> EditorWorkspace::openFile(QString)
-> WorkspaceTaskGate::tryAcquire(Load)
-> WorkspaceMemoryBudget::createAccount
-> MemoryAccount::updateUsage(bootstrap)
-> DocumentIO::loadFileAsync
-> AsyncTaskService 单线程池
-> 1 MiB 分块读取 + 有状态解码 + 渐进更新 MemoryAccount
-> LoadResult
-> EditorWorkspace 校验 operation id
-> 创建 EditorSession，采纳 LoadedDocument 和同一个 MemoryAccount
-> worker 完成回调释放 HeavyTaskToken
-> Workspace 更新唯一 active Session.enabled
```

### 4.2 普通输入

```text
EditorViewItem::keyPressEvent
-> EditorSession::insertText
-> 读取 EditorCursor::snapshot
-> 构造 InsertTextCommand / ReplaceSelectionCommand
-> 1 MiB、文档长度和 MemoryAccount 操作峰值内部准入
-> UndoManager::execute
-> EditCommand::redo
-> DocumentModel::replace
-> TextBuffer -> PieceTable + LineIndex
-> EditResult
-> EditorSession::applyEditResult
-> EditorCursor 更新 + 搜索/高亮失效 + repaintRequested
```

### 4.3 查找与替换

```text
唯一 FindReplaceDialog
-> active EditorSession::findText
-> WorkspaceTaskGate::tryAcquire(Search)
-> SearchService::submit(TextSnapshot, query)
-> SearchEngine
-> SearchResult
-> EditorSession 校验 request id/revision
-> SearchState 保存结果
-> EditorCursor::selectRange

替换按钮
-> EditorSession::replaceCurrent / replaceAll
-> 从 SearchState 读取范围
-> ReplaceSelectionCommand / MultiReplaceCommand
-> UndoManager -> DocumentModel
```

SearchService 不调用 Cursor 或编辑组件。谁调用搜索，谁处理返回结果。

### 4.4 绘制

```text
QQuickItem paint
-> EditorSession::render
-> EditorViewLayout 计算可见范围和几何
-> DocumentModel 读取可见文本
-> EditorSession 私有 buildRenderContext
-> Renderer::paint(QPainter&, const RenderContext&)
```

## 5. 任务门禁

`WorkspaceTaskGate` 通过移动独占的 `HeavyTaskToken` 表示 Load、Save、Search 或 Compaction 的所有权。公开方法内部申请 Token，外部不查询是否可执行。

- 同一时间最多一个有效 Token。
- 取消只设置取消标记，worker 真正完成前 Token 不释放。
- 搜索保留一个运行中任务和最新一个待处理请求，整个序列复用一个 Token。
- 压缩无法取得 Token 时由空闲定时器延迟重试。
- `AsyncTaskService` 的唯一线程池最大线程数为 1，是最后一层串行保证。

任务运行期间 `EditorWorkspace::enabled=false`，所有 Session `enabled=false`。搜索对话框仍可更新查询、取消或关闭当前任务。

## 6. 受管内存

`WorkspaceMemoryBudget` 由 Workspace 唯一持有，硬上限为 `400 * 1024 * 1024` 字节。它只负责账户额度、实际估算占用和操作峰值的记账与准入，不分配业务内存，也不是全局单例。

每个已打开 Session 独占一个 `MemoryAccount`。账户统一覆盖该 Session 的 DocumentStorage 和 Undo/Redo；四个账户共享总预算，不做固定四等分。账户按 4 MiB 块弹性扩展，活动 Session 可保留一个块的操作余量；Session 失活时立即归还未使用额度，关闭时销毁账户并归还全部额度。

编辑、撤销、恢复和压缩通过移动独占的 `OperationMemoryPermit` 预留峰值。操作成功后 Permit 以 Document 与 Undo/Redo 的最新实际估算原子提交，失败或析构时自动归还，外部调用者不做预检查。

加载开始时 Workspace 创建临时账户，之后在每个 1 MiB 读取块后按已生成 Chunk、LineIndex 和元数据渐进更新实际占用。加载成功后该账户直接转交给新 Session，避免释放再申请的预算空档；取消或失败时 PendingLoad 销毁，账户随之归还。

保存按共享 Span 和有限编码块输出，不构造第二份全文。搜索快照共享已有 Buffer，结果数量受限；剪贴板已有 1 MiB 交互上限。因此保存分块、搜索元数据与剪贴板不纳入受管预算，也不建立 `SharedTaskAccount` 或分类账户。

当前 `StorageCompactor` 会临时构造一份完整压缩结果，所以压缩不是可忽略的小任务。`StorageMaintenance` 在提交任务前通过所属 Session 账户预留至少一份当前文档存储大小的峰值，采纳结果后再按实际占用结算。后续若要进一步降低峰值，应将重打包改为有限块增量提交。

## 7. UI 约束

- QML 中只有一个 `FindReplaceDialog`，切换 Session 时结束旧搜索并关闭。
- 每个 EditorPane 只有一个长按弹出的图标浮动菜单。
- 功能键执行后菜单保持显示，仅关闭按钮或显式关闭函数关闭。
- 菜单位置始终夹取在所属 EditorPane 边界内。
- 文档 Action 只绑定统一的 `session.enabled`，具体拒绝原因由 C++ 命令内部判定。
- 禁用 Ctrl+A/C/X/V/Z/Y、保存快捷键和 Shift 方向扩展选区。
- 选区只能在菜单开启多选后由鼠标拖动形成，最大夹取 524288 个 `QChar`。

## 8. 验证规则

- Renderer 不包含 Document、Cursor、Search、Highlight 或 EditorViewLayout 业务头文件。
- Cursor 的 line/column 在前方换行变化但 offset 不变时仍通知刷新。
- 选区半开区间不会产生额外黄色方块。
- 1 MiB 恰好允许，多一个 `QChar` 时 Document、Undo、Cursor 和 Clipboard 均不变化。
- 任意时刻最多一个耗时任务，取消后 Token 只在完成回调释放。
- 所有账户的 granted 总量始终不超过 400 MiB，失败、取消和销毁路径无账户或 Permit 泄漏。
- 100 MiB ASCII NC 文件可以完成分块加载、可见区绘制、搜索和分块保存。
