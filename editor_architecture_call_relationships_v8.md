# Qt 5 大文件编辑器架构说明 v8

## 1. 目标与固定边界

V8 面向不超过 100 MiB 的 NC 文本文件。最多显示四个 `EditorSession`，但只有活动 Session 且工作区空闲时能够接收输入和文档命令。

所有限制集中在不可实例化的 `EditorLimits` 中，使用编译期固定值：

- 原始文件上限：100 MiB。
- 四个 Session 的解码后正文共享额度：400 MiB，按 UTF-16 字节计数。
- 单次交互式正文操作上限：1 MiB，按删除与插入的 UTF-16 字节总量计数。
- 文档行数上限：5,000,000 行。
- Undo 与 Redo 合计最多保留 50 个 `EditCommand`。

MiB 限制统一使用字节；行数和 Command 数是独立的数量限制。文档位置继续按 `QChar` 计数，不增加 Emoji、字素簇或可变视觉宽度支持。

## 2. 总体结构

```mermaid
flowchart TB
    QML["QML: Main / WorkspaceView / EditorPane"] --> Workspace["EditorWorkspace"]
    QML --> View["EditorViewItem"]
    Workspace --> Session["EditorSession 0..4"]
    View <-->|"一一对应"| Session

    subgraph Shared["Workspace 共享对象"]
        Limits["EditorLimits: 固定规则"]
        Quota["WorkspaceDocumentQuota: 400 MiB 正文额度"]
        Gate["WorkspaceTaskGate"]
        Pool["AsyncTaskService: 单线程池"]
        IO["DocumentIO"]
        Search["SearchService"]
    end

    Workspace --> Quota
    Workspace --> Gate
    Workspace --> Pool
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
        Lease["DocumentQuotaLease"]
    end

    Session --> Document
    Session --> Cursor
    Session --> Layout
    Session --> Renderer
    Session --> Undo
    Session --> SearchState
    Session --> Maintenance
    Session --> Lease
    Quota --> Lease

    Undo --> Command["EditCommand"]
    Command --> Document
    Document --> Buffer["TextBuffer"]
    Buffer --> Pieces["PieceTable"]
    Buffer --> Lines["LineIndex"]
    Search --> Engine["SearchEngine"]
```

依赖从界面和用例编排层指向算法与存储层。工具类只执行服务并返回结果，不反向控制 Cursor、窗口或界面。

## 3. 核心职责

### 3.1 EditorWorkspace

`EditorWorkspace` 是工作区组合根和 QML 列表模型：

- 创建、持有和销毁最多四个 Session。
- 维护唯一活动 Session；工作区忙碌时令所有 Session `enabled=false`。
- 编排打开、保存、另存、关闭和异步结果校验。
- 持有唯一 `WorkspaceDocumentQuota`、`WorkspaceTaskGate`、`AsyncTaskService`、`DocumentIO` 和 `SearchService`。
- 将拒绝原因作为五秒非阻塞状态消息转发给 QML。

Workspace 不修改正文、不创建编辑命令、不解释搜索结果。

### 3.2 WorkspaceDocumentQuota

`WorkspaceDocumentQuota` 只记录四个文档的逻辑 UTF-16 正文字节数，不分配业务内存，也不估算进程 RSS、Undo、剪贴板、搜索缓存或任务临时对象。

每个待加载文件或 Session 持有一个 `DocumentQuotaLease`。Lease 可原子扩展或收缩；增长后的总量超过 400 MiB 时保持原值并拒绝。加载成功时同一个 Lease 从 PendingLoad 转交给 Session，关闭或失败时析构归还额度。额度不按窗口四等分，也不从其他 Session 抢占。

### 3.3 EditorSession

`EditorSession` 是单窗口用例编排者：

- 独占 Document、Cursor、ViewLayout、Renderer、UndoManager、SearchState 和 StorageMaintenance。
- 对外提供输入、复制、剪切、粘贴、删除、撤销、恢复、查找和替换等最终命令。
- 在方法内部检查 `enabled`、1 MiB、行数和正文额度，不暴露预检查 API。
- 从 Cursor 读取位置和选区，创建 Command，并通过 UndoManager 执行。
- 处理 `EditResult` 后更新 Cursor、搜索、高亮、布局和重绘状态。
- 组装仅包含当前帧绘制数据的 `RenderContext`。

拒绝发生在正文变化之前，Document、Cursor、Undo 和剪贴板不得出现部分修改。纯删除不申请正文增长额度，但仍受单次 1 MiB 操作限制。

### 3.4 Cursor、布局与渲染

`EditorCursor` 绑定 `TextDocumentReader`，保存 position、anchor 和 preferred column。所有光标及选区变化只能经 Cursor；line 和 column 始终从当前 Document 派生。

`EditorViewLayout` 保存字体度量、视口、滚动和可见范围，完成坐标转换、光标矩形及半开区间选区矩形。它不绘制、不处理输入、不修改正文。

`Renderer` 只执行：

```cpp
void Renderer::paint(QPainter& painter, const RenderContext& context) const;
```

Context 拥有可见文本和可直接绘制的几何、颜色、字体及预编辑数据，不包含 Document、Cursor、SearchState 或布局对象指针。

### 3.5 Document、Command 与 Undo

`DocumentModel` 是正文和元数据的一致性边界。`TextBuffer` 同步协调 `PieceTable` 与 `LineIndex`；PieceTable 支持局部替换和共享 `TextSlice`，LineIndex 支持增量行定位。

`EditCommand` 保存 redo/undo 所需范围、文本切片和建议选区，并报告 `EditFootprint`：删除字符、插入字符、删除换行和插入换行。Session 使用 Footprint 在执行前统一检查 1 MiB、结果行数和正文额度。

`UndoManager` 不拥有字节预算。它只执行 Command、维护 Undo/Redo 分支并限制两栈合计最多 50 条；超出时删除最旧 Undo。单个 Command 必须先通过 Session 的 1 MiB 源头限制，连续普通输入合并达到 1 MiB 后自动开始新 Command。

### 3.6 搜索

`SearchService` 与 `SearchEngine` 是无状态搜索工具，只接收快照和查询并返回 `SearchResult`。`SearchState` 保存单个 Session 的查询、匹配、当前索引、分页和 revision。调用者 `EditorSession` 负责校验结果、更新状态、移动 Cursor，以及为替换创建编辑 Command。

## 4. 关键调用链

### 4.1 打开文件

```text
QML -> EditorWorkspace::openFile(QString)
-> WorkspaceTaskGate::tryAcquire(Load)
-> WorkspaceDocumentQuota::createLease
-> DocumentIO::loadFileAsync
-> AsyncTaskService 单线程池
-> 检查原始文件 <= 100 MiB
-> 分块读取、有状态解码、换行归一化
-> 每块调用 DocumentQuotaLease::tryResize
-> 检查行数 <= 5,000,000
-> LoadResult
-> EditorWorkspace::handleLoadFinished
-> EditorSession::initializeWithQuota
-> PendingLoad 的 Lease 转交 Session
-> worker 完成后 HeavyTaskToken 析构
```

### 4.2 编辑、撤销与恢复

```text
EditorViewItem / 浮动菜单
-> EditorSession 最终命令
-> 读取 EditorCursor 状态
-> 创建 EditCommand
-> EditCommand::footprint
-> EditorLimits 1 MiB 与行数检查
-> DocumentQuotaLease::tryResize（仅正文增长）
-> UndoManager::execute / undo / redo
-> EditCommand::redo / undo
-> DocumentModel::replace...
-> TextBuffer -> PieceTable + LineIndex
-> EditResult
-> EditorSession::applyEditResult
-> EditorCursor / SearchState / Highlight / repaint
```

### 4.3 查找替换

```text
唯一 FindReplaceDialog
-> active EditorSession::findText
-> WorkspaceTaskGate::tryAcquire(Search)
-> SearchService::submit
-> SearchEngine
-> SearchResult
-> EditorSession 校验 requestId 与 revision
-> SearchState
-> EditorCursor::selectRange

替换 -> EditorSession::replaceCurrent / replaceAll
-> ReplaceSelectionCommand / MultiReplaceCommand
-> 统一编辑调用链
```

## 5. 唯一耗时任务

`WorkspaceTaskGate` 用移动独占 `HeavyTaskToken` 表示 Load、Save、Search 或 Compaction。公开入口直接尝试取得 Token，失败时内部拒绝；外部不预检查。取消只设置标记，Token 必须等工作线程完成后才释放。

`AsyncTaskService` 只有一个最大线程数为 1 的线程池，作为最终串行保证。任一耗时任务期间所有 Session 和侧边栏 disabled；查找对话框仍可更新最新查询或取消所属搜索。

## 6. 增量存储压缩

StorageMaintenance 不再在主线程重打包全文，也不构造第二份完整文档：

1. 空闲计时器触发后取得 Compaction Token。
2. 主线程从 Document 取得最多 4 Mi 个 `QChar` 的共享 `TextSlice`。
3. 工作线程只将该 Slice 物化为一个连续块。
4. 主线程通过 `DocumentModel::adoptCompactedRange` 进行等长存储替换。
5. PieceTable 清理已无引用的旧 Buffer，然后提交下一块。
6. 全部完成、取消或 revision 变化后释放同一个 Token。

等长存储替换不改变正文、LineIndex、revision、dirty 状态或 Cursor。Undo 持有的 TextSlice 仍可独立保留其所需旧缓冲。

## 7. UI 与编码约束

- QML 只创建一个 FindReplaceDialog。
- 每个 EditorPane 只有一个长按弹出的图标菜单；功能执行后保持显示，关闭按钮或显式关闭函数才能关闭。
- 菜单拖动始终夹取在所属 Pane 边界内。
- 禁用 Ctrl+A/C/X/V/Z/Y、保存快捷键和 Shift 扩展选区；正文操作通过菜单执行。
- 多选拖动最多 524288 个 `QChar`。
- 错误和拒绝原因只在底部状态栏非阻塞显示五秒。
- 保持 UTF-8、UTF-8 BOM、UTF-16LE/BE BOM 和 GB18030 回退支持。

## 8. 架构不变量

- `used document quota <= 400 MiB`，Lease 失败不改变原额度。
- `undo count + redo count <= 50`。
- 单次交互操作删除与插入 UTF-16 字节和不超过 1 MiB。
- 文档行数不超过 5,000,000。
- 任意时刻只有一个耗时任务，且耗时任务期间没有正文编辑。
- Renderer 不依赖 Document、Cursor、Search、Highlight 或 ViewLayout 业务头文件。
- SearchService 不调用 Cursor、编辑或 QML。
- 压缩峰值随固定块大小增长，不随全文长度生成第二份完整副本。

NC 语义解析、多光标和同一文档多窗口共享仍不在当前阶段。
