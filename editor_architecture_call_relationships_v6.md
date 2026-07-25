# Qt 5 大文件编辑器架构说明 v6

## 1. 文档目的

本文档定义并记录 v6 重构后的架构。目标是在保持约 100 MiB 文本文件流畅编辑能力的前提下，删除不必要的中间编排层，明确每个类的唯一职责、所有权和依赖方向。

本文档是当前实现和后续验收的依据。若实现与本文档冲突，应先修改架构文档并说明原因，而不是在代码中增加隐式例外。

## 2. 当前范围与约束

- 最多同时打开四个编辑窗口。
- 一个 `EditorViewItem` 对应一个 `EditorSession`。
- 一个 `EditorSession` 当前独占一个 `DocumentModel` 和一个 `EditorCursor`。
- `EditorSession` 由 `EditorWorkspace` 创建和销毁，QML/`EditorViewItem` 只持有引用。
- 文件路径在 C++/QML 边界统一使用 `QString`。
- 当前只实现单窗口单光标。
- 同一文档多窗口共享、单窗口多光标暂不实现。
- NC 语义解析、诊断和代码块分析属于后期任务，本阶段不增加相关架构类。
- 现有轻量高亮能力仅作为可选旁路功能保留，不进入编辑主调用链。

## 3. 核心原则

1. `PieceTable` 和 `LineIndex` 是大文件文本存储的基础，不承担窗口、编辑历史或 UI 职责。
2. `EditorSession` 是单窗口组合根和用例编排者，但不实现搜索、存储、布局和绘制算法。
3. 所有文档修改必须通过 `EditCommand -> DocumentModel` 完成，并由 `UndoManager` 管理历史。
4. 所有光标位置和选区变化只能通过 `EditorCursor` 的公开方法完成。
5. `EditCommand` 不持有、不调用也不修改 `EditorCursor`。
6. 下层服务只接收参数并返回结果；谁调用服务，谁解释并处理返回结果。
7. Renderer 及其他读取者只能读取文档、光标、视口和搜索状态，不能反向修改这些对象。
8. 大文件操作使用分片、只读快照、版本校验、资源预留和可取消后台任务。
9. 同一个业务状态只能存在一个事实来源，禁止在多个类中保存可独立变化的副本。
10. 类的数量不是判断复杂度的依据；没有独立算法或独立生命周期的转发类应合并或删除。

## 4. 目标架构总览

```mermaid
flowchart TB
    QML["QML Workspace"] --> Workspace["EditorWorkspace"]
    Workspace --> Session["EditorSession 0..4"]
    View["EditorViewItem"] <-->|"一一对应"| Session

    subgraph Shared["工作区共享服务"]
        IO["DocumentIO"]
        Search["SearchService"]
        Async["AsyncTaskService"]
        Budget["ResourceBudget"]
    end

    Workspace --> IO
    Workspace --> Search
    Workspace --> Async
    Workspace --> Budget

    subgraph PerSession["EditorSession 直接持有"]
        Document["DocumentModel"]
        Cursor["EditorCursor"]
        Viewport["ViewportController"]
        Layout["LayoutEngine"]
        Renderer["Renderer"]
        Undo["UndoManager"]
        SearchState["SearchState"]
        Maintenance["StorageMaintenance"]
    end

    Session --> Document
    Session --> Cursor
    Session --> Viewport
    Session --> Layout
    Session --> Renderer
    Session --> Undo
    Session --> SearchState
    Session --> Maintenance

    Undo --> Command["EditCommand"]
    Command --> Document

    Document --> Buffer["TextBuffer"]
    Buffer --> Pieces["PieceTable"]
    Buffer --> Lines["LineIndex"]

    Search --> SearchEngine["SearchEngine"]
    Maintenance --> Compactor["StorageCompactor"]
```

架构只有五条主要业务路径：

```text
光标：EditorViewItem/QML -> EditorCursor
编辑：EditorViewItem/QML -> EditorSession -> UndoManager -> EditCommand -> DocumentModel
渲染：EditorViewItem -> EditorSession -> Renderer
搜索：EditorSession -> SearchService -> SearchResult -> EditorSession
文件：QML -> EditorWorkspace -> DocumentIO -> EditorWorkspace
```

`StorageMaintenance`、轻量高亮和资源统计是旁路能力，不得插入编辑主调用链。

## 5. 所有权与生命周期

```text
EditorWorkspace
|-- AsyncTaskService
|-- ResourceBudget
|-- DocumentIO
|-- SearchService
|-- file operation records
`-- EditorSession[0..3]
    |-- DocumentModel
    |   `-- TextBuffer
    |       |-- PieceTable
    |       `-- LineIndex
    |-- EditorCursor
    |-- ViewportController
    |-- LayoutEngine
    |-- Renderer
    |-- UndoManager
    |   `-- undo/redo EditCommand stacks
    |-- SearchState
    |-- SearchTaskHandle
    |-- StorageMaintenance
    `-- lightweight transient input/highlight state
```

所有被异步任务引用的组件必须早于 `AsyncTaskService` 停止使用，并早于它销毁。工作区关闭顺序固定为：

```text
禁止提交新任务
-> 取消文件任务
-> 请求所有EditorSession停止搜索和存储维护任务
-> 等待任务结束
-> 销毁EditorSession
-> 销毁共享服务和AsyncTaskService
```

异步回调只能通过 `QPointer`、任务句柄或其他可验证生命周期的方式返回，禁止捕获裸 `EditorSession*` 后跨线程长期持有。

## 6. 工作区与文件 I/O

### 6.1 EditorWorkspace

唯一职责：管理编辑窗口及其文件生命周期。

- 继承 `QAbstractListModel`，向 QML 暴露 Session 列表和活动 Session。
- 创建、持有和销毁 `EditorSession`。
- 维护最多四窗口、重复文件名/路径限制和活动窗口索引。
- 分配文件 operation ID，维护加载、保存、取消和进度状态。
- 调用 `DocumentIO`，处理 `LoadResult`/`SaveResult` 并决定创建、更新或关闭 Session。
- 持有工作区共享的 `ResourceBudget`、`AsyncTaskService`、`DocumentIO` 和 `SearchService`。
- 负责“保存后关闭”“关闭全部”等跨 Session 用例。

明确禁止：

- 不直接读取、编码或解码文件正文。
- 不创建编辑命令，不修改 Cursor 和 DocumentModel 内容。
- 不处理搜索结果、选区和渲染。

原 `WorkspaceFileCoordinator` 的 operation ID 和任务记录合并为 `EditorWorkspace` 私有实现，不再保留独立协调类。

### 6.2 DocumentIO

唯一职责：在文件系统和不可变文档数据之间转换。

- 分块读取、编码检测、换行归一化和加载结果构建。
- 分块编码、临时文件写入和原子替换。
- 报告进度并响应取消。
- 只返回带 operation ID 的结果，不创建或查找 Session。

`DocumentIO` 不解释“保存成功后是否关闭窗口”等业务含义。

## 7. EditorSession

`EditorSession` 是单编辑窗口的组合根、QML 门面和用例编排者。它可以协调组件，但不能吸收组件内部算法。

主要职责：

- 持有单窗口的 Document、Cursor、Viewport、Layout、Renderer、Undo、搜索状态和维护组件。
- 提供插入、删除、剪切、粘贴、撤销、恢复、查找和替换等窗口级 API。
- 读取 `CursorSnapshot` 创建对应 `EditCommand`。
- 通过唯一私有入口 `executeCommand()` 执行所有新编辑。
- 处理 `EditResult`：调用 Cursor 修正位置、更新 Viewport、使渲染/搜索状态失效并触发属性通知。
- 调用 SearchService，验证 request ID 和 document revision 后保存搜索结果。
- 决定当前搜索结果如何选中和显示。
- 生成保存快照并在 Workspace 确认保存成功后标记文档状态。
- 保存 IME 预编辑、覆盖模式和多选模式等轻量窗口状态。

明确禁止：

- 不实现文本存储、搜索扫描、布局计算、绘制或文件编解码算法。
- 不直接改写 Cursor 内部字段。
- 不绕过 UndoManager 调用 Command 完成用户编辑。
- 不让搜索、渲染或维护服务反向决定窗口行为。

建议的核心接口形态：

```cpp
class EditorSession : public QObject {
    Q_OBJECT
    Q_PROPERTY(EditorCursor* cursor READ cursor CONSTANT)

public:
    void insertText(const QString& text);
    void deleteBackward();
    void deleteForward();
    Q_INVOKABLE void deleteSelection();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    void render(QPainter* painter, const RenderContext& context);
    int positionAt(const QPointF& point) const;

private:
    EditResult executeCommand(std::unique_ptr<EditCommand> command);
    void applyEditResult(const EditResult& result);
};
```

QML 命令接口使用属性通知和 `errorOccurred` 报告结果，内部仍以 `EditResult` 作为唯一结果协议。`executeCommand()` 是实现细节，不是新增架构类；它统一负责资源预留、命令执行和实际资源用量刷新，`applyEditResult()` 负责光标建议、维护通知和界面通知。

## 8. 光标、视口与布局

### 8.1 EditorCursor

唯一职责：维护并改变光标和选区状态。

保存：

- 当前文本 offset/head。
- 选择 anchor。
- 归一化选区。
- 上下移动时的 preferred column。
- 必要的 CursorAffinity。

提供：

- 左右、上下、按行和文档首尾移动。
- 设置位置、设置选区、扩展选区、全选和清除选区。
- `snapshot()` 返回不可变 `CursorSnapshot`。
- `applyChangeSet()` 根据文档变化修正 position 和 anchor。
- `applyEditResult()` 或等价方法接收位置/选区建议。

`EditorCursor` 绑定 `const TextDocumentReader&`，只读取长度和行列映射。它不执行文档修改，也不控制视口。

所有光标变化必须使用以下形式：

```text
键盘移动       -> EditorCursor::move...
鼠标定位       -> EditorCursor::setPosition
鼠标拖选       -> EditorCursor::setPosition(..., Extend)
搜索结果选中   -> EditorCursor::selectRange
编辑结果定位   -> EditorCursor::applyEditResult
文档变化修正   -> EditorCursor::applyChangeSet
```

禁止任何其他类直接写入 position、anchor 或 selection。

### 8.2 ViewportController

`ViewState` 合并进 `ViewportController`。该类同时拥有视口状态和视口行为：

- 保存 scrollX、scrollY、viewportSize、firstVisibleLine 和 lastVisibleLine。
- 计算滚动边界、滚动条 position/size 和可见行范围。
- 将指定 offset 滚动到可见区域。
- 在文档或窗口尺寸变化后夹取滚动位置。

它不修改 Cursor 和 DocumentModel。

### 8.3 LayoutEngine

唯一职责：编辑器文本布局和几何转换。

- 计算字体指标、行高、字符宽度和 gutter 宽度。
- 完成 point、offset、line/column 和 rectangle 之间的转换。
- 生成选区矩形和光标矩形。
- 只处理可见区域，禁止构建全文逐行布局对象。

它不保存业务状态，不触发编辑、滚动或重绘。

## 9. EditorViewItem 与输入边界

`EditorViewItem` 是 Qt Quick 和编辑器核心之间的 UI 适配器：

- 接收键盘、鼠标、滚轮和输入法事件。
- 将导航事件直接映射为 `EditorCursor` 方法调用。
- 将插入、删除、粘贴和 IME 提交映射为 `EditorSession` 方法调用。
- 使用 `EditorSession::positionAt()` 完成鼠标坐标命中测试，再调用 Cursor 设置位置。
- 绘制时调用 `EditorSession::render()`。
- 监听 Session 的 `repaintRequested` 并调用 `update()`。

原 `InputController` 和通用 `InputIntent` 转发链删除。事件适配属于 `EditorViewItem`，不需要独立 QObject 再发送一次信号。

长按菜单、按钮状态和对话框仍属于 QML 表现层。它们只能调用 Session/Workspace/Cursor 的公开 API。

## 10. 渲染

### 10.1 Renderer

唯一职责：根据只读输入绘制当前可见区域。

输入包括：

- `const DocumentModel&`
- `const EditorCursor&`
- `const ViewportController&`
- `const LayoutEngine&`
- `const SearchState&`
- 轻量输入法和高亮状态
- `RenderContext`

Renderer 可以拥有渲染缓存，但缓存必须按 `ChangeSet`、revision、视口或字体变化明确失效。

Renderer 不得：

- 修改 Document、Cursor、Viewport 或 SearchState。
- 发起搜索和解析。
- 决定光标是否需要滚动到可见区域。
- 保存与 Session 重复的业务状态。

调度方式：

```text
Cursor/Document/Viewport/SearchState发生变化
-> EditorSession判断渲染影响
-> Renderer失效必要缓存
-> EditorSession发出repaintRequested
-> EditorViewItem::update
-> EditorViewItem调用EditorSession::render
```

## 11. 文档与底层存储

### 11.1 DocumentModel

唯一职责：作为文档内容和文档元数据的一致性边界。

- 持有 `TextBuffer`。
- 提供只读 `TextDocumentReader` 能力。
- 维护 revision、contentStateId、dirty、编码、换行和文件路径元数据。
- 提供 replace、批量 replace、快照和存储采纳操作。
- 每次成功修改返回/发出准确的 `ChangeSet`。

虽然 DocumentModel 暴露底层修改函数，但架构上只有 `EditCommand` 和受控的加载/压缩采纳路径可以调用它们。

### 11.2 TextBuffer

`TextBuffer` 是正文存储聚合体，组合 `PieceTable` 和 `LineIndex`：

- 保证正文和行索引在一次修改后保持一致。
- 提供分片读取、`TextSlice`、范围替换和批量替换。
- 不保存文件路径、dirty、revision、Cursor 或 Undo 状态。

### 11.3 PieceTable

- 管理原始缓冲区、追加缓冲区和 piece 描述。
- 插入和删除主要调整 piece，不复制全文。
- 提供 span/chunk/TextSlice 读取和压缩后存储采纳。
- 提供包含缓冲区、QString 容器和 piece 节点的保守内存估算。

### 11.4 LineIndex

- 维护行起始 offset。
- 提供 offset、line 和 column 互转。
- 根据单次或批量修改增量更新，避免每次编辑扫描全文。
- 将 block、行起始数组和延迟 delta 树纳入文档内存估算。

本文档统一使用现有名称 `TextBuffer` 和 `PieceTable`，不再增加 `PieceBuffer` 这一第三种名称。

## 12. Command 与 UndoManager

### 12.1 EditCommand

Command 只描述一次可撤销的文档变化：

```cpp
class EditCommand {
public:
    virtual EditResult redo(DocumentModel& document) = 0;
    virtual EditResult undo(DocumentModel& document) = 0;
    virtual EditFootprint estimate(const DocumentModel& document,
                                   EditDirection direction) const = 0;
};
```

- 保存 undo/redo 所需的最小范围和 `TextSlice`。
- 支持连续输入合并。
- `MultiReplaceCommand` 表示一次可撤销的全部替换。
- 返回 `EditResult`，不直接处理结果。
- 不依赖 Session、Cursor、Viewport、Renderer、SearchService 或 QML。

### 12.2 UndoManager

`UndoManager` 由每个 `EditorSession` 独占，并拥有 Command 栈：

```cpp
EditResult execute(std::unique_ptr<EditCommand> command,
                   DocumentModel& document);
EditResult undo(DocumentModel& document);
EditResult redo(DocumentModel& document);
```

职责包括：

- 首次执行 Command 并在成功后写入 undo 栈。
- 维护 undo/redo 栈和分支清理。
- 合并连续输入。
- 按估算内存限制裁剪历史。
- 在结果中显式返回 `HistoryDelta`，不通过破坏性的 `takeDiscardedHistory()` 让其他类拉取状态。

UndoManager 不修改 Cursor。undo/redo 返回后，由 Session 调用 Cursor 的方法更新状态。

### 12.3 EditResult

编辑层和 Session 之间只使用一个明确结果协议：

```cpp
struct EditResult {
    EditStatus status;
    ChangeSet changes;
    std::optional<SelectionRange> suggestedSelection;
    HistoryDelta history;
    ResourceDelta resources;
    QString error;
};
```

`suggestedSelection` 只是数据，不能让 Command 获得 Cursor 引用。

## 13. 搜索与替换

### 13.1 SearchService

`SearchService` 是由 Workspace 持有、供多个 Session 共享的可重入工具服务。

- 接收不可变 `TextSnapshot`、查询参数、request ID 和 revision。
- 将纯搜索计算提交给 `AsyncTaskService`。
- 返回 `SearchTaskHandle`，由调用它的 Session 持有和取消。
- 允许不同 Session 的任务独立存在，取消一个任务不能影响其他 Session。
- 返回 `SearchResult`，不保存当前匹配状态。
- 同一 Session 由 Session 合并快速连续请求，只保留一个运行任务和一个最新待执行请求；该策略不进入 SearchService。
- 搜索快照预算租约由 GUI 线程完成回调持有，禁止在工作线程释放 ResourceBudget 状态。

SearchService 禁止引用 DocumentModel、Cursor、Viewport、SearchState、UndoManager 或 EditCommand。

`SearchEngine` 是 SearchService 内部的纯算法实现，对 span/chunk 流式扫描，不拼接 100 MiB 全文。

### 13.2 SearchState

`SearchState` 是每个 Session 持有的普通状态对象，不继承 `SearchResultStore`：

- query、request ID、document revision 和 busy。
- 当前结果页、总匹配数、分页状态和 current index。
- 查询过长、结果受限和错误状态。

Renderer 只读取它的不可变视图。Session 是唯一可以写入 SearchState 的对象。

### 13.3 替换职责

- SearchService 只返回匹配。
- Session 决定当前匹配如何选中，并通过 Cursor 改变选区。
- 替换当前项由 Session 根据 Cursor/SearchState 创建 `ReplaceSelectionCommand`。
- 全部替换由 Session 根据匹配列表创建单个 `MultiReplaceCommand`。
- SearchService 不调用导航、Cursor 或编辑类。

## 14. 资源预算与大文件限制

`ResourceBudget` 是工作区级资源账本。所有可能产生大额分配的操作先持有 RAII 预留，完成或取消后释放，再在同一 GUI 线程调用栈内刷新实际分类用量：

```cpp
BudgetLease lease = budget.tryReserve(owner, category, estimatedBytes);
if (!lease)
    return ResourceLimitExceeded;

performOperation();
lease.release();
refreshCommittedUsage();
```

至少区分以下类别：

- DocumentStorage
- UndoHistory
- FileLoad
- SearchSnapshot
- SaveSnapshot
- CompactionPeak
- Clipboard

`DocumentStorage` 必须至少包含文本缓冲区、PieceTable 节点和 LineIndex 容量，不能只统计字符串正文。编辑峰值按“文本 + 命令负载 + 最坏换行索引”保守估算；文件加载按输入字节的最坏解码/行索引倍数预留。

所有可能增加文档长度的操作都必须在执行前预测：

- 键盘输入和 IME 提交。
- 粘贴、剪切后的恢复、替换和全部替换。
- undo 和 redo。
- 文件加载和压缩结果采纳。

多个并发文件加载必须分别持有预留，禁止仅依据当前已提交用量做非原子检查。

## 15. 存储维护

### 15.1 StorageMaintenance

该类保留，因为它具有独立策略和异步生命周期，但它是 Session 的旁路组件，不是编辑中间层。

- Session 在成功处理 `EditResult` 后显式传入 `HistoryDelta` 和存储统计。
- 根据 piece 数量、废弃历史量和空闲时间决定是否压缩。
- 管理定时器、取消标志、revision 校验和资源预留。
- 只在结果 revision 仍匹配时让 DocumentModel 采纳压缩结果。

禁止通过无参数通知后调用 `UndoManager::take...()` 拉取破坏性状态。

### 15.2 StorageCompactor

- 只接收不可变快照。
- 纯计算紧凑 chunks。
- 支持取消并返回 revision。
- 不访问实时 DocumentModel、Session 或 Cursor。

## 16. 轻量高亮边界

当前 `ParserService/HighlightStore` 不属于主体架构，也不扩展为 NC 语义分析系统。

若保留当前高亮功能：

- Session 根据文档/可见区变化调用轻量 `ParserService`。
- 当前 `ParserService` 只是同步可见区词法高亮缓存维护器，可直接维护其绑定的 `HighlightStore`，但不得进入编辑、搜索或历史调用链。
- Renderer 只读取高亮状态。
- 编辑类、Cursor 和 DocumentModel 不调用高亮服务。

未来异步 NC 解析不能沿用直接写 Store 的方式；它应建立在只读快照、ChangeSet、revision 和可见区边界之上，只返回结果，由 Session 验证后采纳。本次重构不创建相关空壳类。

## 17. 主要调用链

### 17.1 打开文件

```text
QML
-> EditorWorkspace::openFile(QString)
-> ResourceBudget预留加载峰值
-> DocumentIO::loadAsync(operationId, path)
-> AsyncTaskService
-> LoadResult(operationId)
-> EditorWorkspace验证路径、任务和预算
-> 创建EditorSession
-> DocumentModel::initialize
-> QML模型新增EditorViewItem
```

### 17.2 光标移动

```text
EditorViewItem::keyPress/mousePress
-> EditorCursor::move.../setPosition/selectRange
-> EditorCursor发出状态变化
-> EditorSession更新Viewport并请求重绘
```

任何中间步骤都不得直接写 Cursor 状态。

### 17.3 输入和粘贴

```text
EditorViewItem
-> EditorSession::insertText
-> 读取CursorSnapshot
-> 创建InsertTextCommand或ReplaceSelectionCommand
-> EditorSession::executeCommand
-> ResourceBudget预留
-> UndoManager::execute
-> EditCommand::redo(DocumentModel&)
-> DocumentModel::replace
-> EditResult
-> EditorSession::applyEditResult
-> EditorCursor::applyEditResult/applyChangeSet
-> ViewportController::ensureOffsetVisible
-> Renderer失效并请求重绘
```

### 17.4 撤销与恢复

```text
QML
-> EditorSession::undo/redo
-> UndoManager预览目标Command的EditFootprint
-> ResourceBudget预留
-> UndoManager::undo/redo(DocumentModel&)
-> EditResult
-> EditorSession处理结果
-> EditorCursor更新
-> Viewport与Renderer更新
```

### 17.5 查找

```text
QML
-> EditorSession::findText
-> 创建带revision的TextSnapshot并预留资源
-> SearchService::submit
-> SearchEngine后台扫描
-> SearchResult(requestId, revision)
-> EditorSession拒绝过期结果
-> 写入SearchState
-> EditorCursor::selectRange(currentMatch)
-> Viewport显示当前匹配
-> 请求重绘
```

### 17.6 替换

```text
EditorSession读取SearchState/CursorSnapshot
-> 创建ReplaceSelectionCommand或MultiReplaceCommand
-> executeCommand
-> UndoManager
-> DocumentModel
-> EditResult
-> Session更新Cursor、搜索状态、Viewport和Renderer
```

### 17.7 渲染

```text
EditorViewItem::paint
-> EditorSession::render
-> Renderer::paint
-> 只读取Document/Cursor/Viewport/Layout/Search/Highlight
-> 只绘制可见行和可见列
```

### 17.8 保存

```text
QML
-> EditorWorkspace::saveSession
-> EditorSession::createSaveSnapshot
-> ResourceBudget预留快照峰值
-> DocumentIO::saveAsync
-> SaveResult(operationId, revision, contentStateId)
-> EditorWorkspace验证目标Session
-> EditorSession::markSaved
```

## 18. 现有类的重构映射

| 现有类 | v6 处理方式 |
|---|---|
| `EditorWorkspace` | 保留并吸收文件任务协调职责 |
| `WorkspaceFileCoordinator` | 删除，职责合并进 `EditorWorkspace` |
| `EditorSession` | 保留，成为唯一窗口级编排者 |
| `EditorController` | 删除，职责分别进入 Session、Cursor、Viewport 和 Layout |
| `EditCoordinator` | 删除，策略收敛为 Session 私有 `executeCommand()` |
| `InputController` | 删除，Qt事件适配进入 `EditorViewItem` |
| `InputIntent` | 删除或仅保留为局部实现细节，不再形成调用层 |
| `ViewState` | 删除，状态并入 `ViewportController` |
| `EditorState` | 删除，轻量输入状态并入 Session |
| `EditorCursor` | 保留，成为唯一光标状态修改入口 |
| `UndoManager` | 保留并负责首次执行和历史栈 |
| `EditCommand` | 保留，继续保持文档级纯命令 |
| `SearchService` | 保留，改为工作区共享、可重入、返回任务句柄的工具服务 |
| `SearchEngine` | 保留为 SearchService 内部纯算法 |
| `SearchState` | 保留为 Session 独占的组合状态 |
| `SearchResultStore` | 删除并合并进 `SearchState` |
| `Renderer` | 保留，由 Session 持有和调度 |
| `LayoutEngine` | 保留为纯布局/几何组件 |
| `StorageMaintenance` | 保留为 Session 旁路维护组件 |
| `StorageCompactor` | 保留为纯后台计算工具 |
| `ParserService/HighlightStore` | 暂作可选兼容旁路，不进入主体调用链 |

## 19. 禁止依赖规则

v6 实现必须持续满足：

```text
EditorCursor       -X-> DocumentModel写接口
EditorCursor       -X-> UndoManager/EditCommand
ViewportController -X-> EditorCursor写接口
Renderer           -X-> 任意状态写接口
SearchService      -X-> EditorSession/DocumentModel/Cursor/SearchState
EditCommand        -X-> EditorSession/Cursor/Viewport/Renderer/QML
DocumentModel      -X-> Cursor/Undo/Search/Renderer/Workspace
DocumentIO         -X-> EditorSession/EditorWorkspace业务状态
StorageMaintenance -X-> Cursor/Renderer/SearchService
```

其中 `-X->` 表示禁止依赖。

允许的主要依赖方向：

```text
QML/EditorViewItem
-> EditorWorkspace / EditorSession / EditorCursor
-> 组件服务
-> DocumentModel / EditCommand
-> TextBuffer
-> PieceTable + LineIndex
```

## 20. 重构验收标准

架构验收：

- 不再存在 `WorkspaceFileCoordinator`、`EditorController`、`EditCoordinator`、`ViewState` 和 `SearchResultStore` 的运行时职责。
- `EditorSession` 是唯一窗口级用例编排者。
- 所有 Cursor 状态写入均可追踪到 `EditorCursor` 公共方法。
- 所有用户文档修改均可追踪到 UndoManager 管理的 EditCommand。
- SearchService、DocumentIO 和 StorageCompactor 只返回结果，不处理上层业务。
- 不存在无参数通知后再破坏性拉取共享状态的流程。
- 每一种可变状态只有一个事实来源。

功能验收：

- 打开、保存、另存、关闭、保存后关闭和最多四窗口行为保持不变。
- 输入、IME、粘贴、删除、替换和全部替换可撤销、可恢复。
- 光标移动、鼠标拖选、多选模式和搜索选中行为保持正确。
- 右侧滚动条可到达 100%，状态栏显示真实光标行。
- 长按菜单状态不因选择或编辑动作被隐式关闭。
- 搜索结果按 request ID/revision 隔离，跨 Session 不串状态。
- 资源超限时编辑、redo、加载、搜索快照和压缩能够在分配前拒绝。
- 100 MiB 文件只渲染可见内容，不因日常编辑、搜索或撤销拼接全文。

测试验收：

- 现有单元测试全部通过。
- 为 Cursor 唯一修改入口、Command执行、undo/redo资源检查和异步取消补充测试。
- Qt MinGW 的 qmake 和 CMake 构建均通过。
- 对大文件打开、滚动、编辑、查找、替换、撤销和恢复进行手工回归。

## 21. 后续扩展边界

当前架构不提前实现多窗口共享文档、多光标或 NC 语义分析，但保留以下自然演进路径：

- 多光标：Session 持有多个 Cursor，单次 ChangeSet 依次修正所有 Cursor。
- 多窗口共享文档：将 `DocumentModel + UndoManager` 提取为共享文档对象，Session 继续独占 Cursor、Viewport 和 Renderer。
- NC 分析：消费 TextSnapshot、ChangeSet 和 revision，异步返回高亮/诊断结果，Session 验证后交给 Renderer。

这些扩展不能改变当前核心规则：Command 只修改文档，Cursor 只维护光标状态，下层服务只返回结果，Session 负责用例编排。

## 22. v6 实现状态

截至 2026-07-16，本文档描述的主体重构已经落地：

- 已删除 `WorkspaceFileCoordinator`、`EditorController`、`EditCoordinator`、`InputController`、`InputIntent`、`EditorState`、`ViewState` 和 `SearchResultStore`。
- `EditorWorkspace` 直接管理文件 operation ID、并发记录、共享 SearchService 和工作区资源预算。
- `EditorSession` 成为唯一窗口级编排者，所有编辑和 undo/redo 经过统一资源预判与 Command 执行入口。
- `EditorCursor` 是光标和选区的唯一状态写入口；`EditorViewItem` 只做 Qt 事件适配。
- 文档资源估算已覆盖字符串缓冲区、PieceTable 节点和 LineIndex；搜索、加载、保存、压缩和剪贴板均进入分类预算。
- 同一 Session 的快速连续搜索已合并为“一个运行任务 + 一个最新请求”，不同 Session 仍可独立并发。
- Qt 5.15.1 MinGW 的 qmake Release 和 CMake Release 构建通过。
- 111 个核心功能/100 MiB 压力用例和 9 个架构约束用例全部通过。
