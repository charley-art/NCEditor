# Qt 5 大文件编辑器架构说明 v5

## 1. 范围与约束

当前目标是让约 100 MiB 的文本文件在 Qt 5.15/QML 中保持可用的打开、渲染、编辑、撤销、恢复、查找和替换能力。

当前约束：

- 最多四个编辑窗口。
- 一个窗口对应一个 `EditorSession` 和一个文档。
- 文件路径在 C++/QML 边界统一使用 `QString`。
- 当前只实现单窗口单光标。
- 同一文档被多个窗口共享、单窗口多光标暂不实现。
- NC 语义解析、诊断和代码块分析属于非常后期任务，不在本阶段架构和实现范围内。
- 现有 `ParserService` 只承担轻量可见区高亮兼容职责，不应扩展成 NC 语义解析器。

## 2. 核心原则

1. QML 只负责界面、动作绑定和输入事件转交，不持有大文件全文。
2. 文档、光标、视口、编辑、搜索、存储维护和文件生命周期分别建模。
3. 下层服务只返回结果，不决定调用者如何使用结果。
4. 谁调用服务，谁处理服务返回值；跨模块副作用由上层编排者发起。
5. 所有内容修改统一经过 `EditCoordinator -> EditCommand -> DocumentModel`。
6. `EditCommand` 只描述可撤销的文档变化，不操作光标、选区、视口或 QML。
7. 大文件操作使用分片、快照、可取消后台任务和版本校验，避免主线程复制全文。

## 3. 所有权结构

```text
EditorWorkspace
├── ResourceBudget
├── AsyncTaskService
├── WorkspaceFileCoordinator
│   └── DocumentIO
└── EditorSession[0..3]
    ├── DocumentModel
    │   ├── TextBuffer
    │   │   └── PieceTable
    │   └── LineIndex
    ├── EditorCursor
    ├── UndoManager
    ├── EditCoordinator
    ├── ViewState
    ├── LayoutEngine
    ├── ViewportController
    ├── EditorController
    ├── InputController
    ├── SearchState
    ├── SearchService
    │   └── SearchEngine
    ├── StorageMaintenance
    │   └── StorageCompactor
    ├── Renderer
    └── lightweight highlight compatibility components
```

`EditorSession` 是单窗口的组合根和用例编排者。它可以协调多个下层能力，但下层类之间不应通过反向指针形成隐式业务流程。

## 4. 类职责

### 4.1 工作区和 I/O

`EditorWorkspace`

- 维护会话列表、活动窗口、最多四窗口和重名限制。
- 处理打开/保存结果，并决定创建会话、更新路径、标记已保存或关闭窗口。
- 持有全局 `ResourceBudget`。
- 不读取或编码文件内容。

`WorkspaceFileCoordinator`

- 为每次打开和保存分配稳定的 operation ID。
- 维护任务的开始、进度、取消和结束边界。
- 将 `DocumentIO` 的结果连同 operation ID 返回给 `EditorWorkspace`。
- 不创建/关闭 `EditorSession`，不解释保存结果的业务含义。

`DocumentIO`

- 分块读取、编码探测、换行归一化、分块编码和原子保存。
- 响应取消标志并报告进度。
- 不管理窗口、活动文档或“保存后关闭”等用例。

`AsyncTaskService`

- 提供 I/O、后台计算和维护任务的受限线程池。
- 析构时等待线程池完成；接收者使用 `QPointer` 防止回调悬空。

### 4.2 文档和读取接口

`DocumentModel`

- 文档的一致性边界，组合 `TextBuffer/PieceTable` 与 `LineIndex`。
- 提供替换、批量替换、快照、版本、脏状态和保存状态。
- 修改完成后发出 `ChangeSet`。
- 不持有光标、视口、搜索状态或撤销栈。

`TextDocumentReader`

- 光标和布局所依赖的只读文档协议。
- 隔离 `EditorCursor` 对 `DocumentModel` 具体实现的依赖。

`TextBuffer/PieceTable`

- 使用原始缓冲区、追加缓冲区和 piece 描述文本。
- 插入/删除主要调整 piece，避免每次编辑复制全文。
- 提供分片读取、`TextSlice` 和压缩后存储采纳能力。

`LineIndex`

- 维护行起点，支持 offset、行号和列号互转。
- 根据 `ChangeSet` 增量更新；批量替换只重建一次受影响索引。

### 4.3 光标、视口和输入

`EditorCursor`

- 绑定一个 `TextDocumentReader`。
- 持有位置、anchor/head、选区和纵向移动首选列。
- 提供移动、扩展选择、设置选择等行为。
- 不修改文档，也不滚动视口。

`ViewState`

- 保存滚动偏移、视口尺寸和可见范围等纯状态。

`ViewportController`

- 计算滚动边界、归一化滚动条位置/尺寸和可见范围。
- 负责将指定 offset 滚动到可见区。
- 不修改光标和文档。

`InputController`

- 将键盘、鼠标、滚轮和输入法事件转换成 `InputIntent`。
- 不访问文档、剪贴板、光标、控制器或会话。

`EditorController`

- 执行当前窗口的光标、选择、编辑和视口用例。
- 调用 `EditCoordinator` 后处理 `EditResult`：更新光标建议位置、布局失效并通知重绘。
- 不维护撤销栈，不判断存储何时压缩，不执行搜索。

### 4.4 编辑和 Command 层

`EditCoordinator`

- 所有文档修改的统一入口：输入、粘贴、剪切、删除、IME、替换和全部替换。
- 在创建命令前预判操作后的文档长度和工作区内存峰值。
- 创建并执行 `EditCommand`，成功后交给 `UndoManager`。
- 返回 `EditResult`，不直接操作光标。

`EditCommand` 及具体命令

- 保存 redo/undo 所需的最小文本切片和范围。
- `redo(DocumentModel&)`、`undo(DocumentModel&)` 返回 `EditResult`。
- 支持连续输入合并和内存估算。
- 不依赖 `EditorCursor`、`ViewState` 或 QML。

`UndoManager`

- 维护 undo/redo 栈、分支清理、命令合并和历史内存上限。
- 返回撤销/恢复的 `EditResult`。
- 只上报被淘汰历史的字节数/命令数，不决定 PieceTable 是否压缩。

`EditResult`

- 描述是否应用、`ChangeSet`、建议选区、错误和历史变化。
- 是编辑层与调用者之间唯一的结果协议。

### 4.5 搜索与替换

`SearchEngine`

- 对不可变 `TextSnapshot` 做纯扫描。
- 跨 span/chunk 使用流式 KMP，不拼接 100 MiB 全文。
- 返回带 request ID、revision、分页信息和匹配范围的 `SearchResult`。

`SearchService`

- 只负责搜索任务的异步提交、取消和最新待执行请求。
- 不引用 `DocumentModel`、`EditorCursor`、`SearchState` 或编辑类。

`SearchState`

- 由 `EditorSession` 持有。
- 保存查询、request ID、文档 revision、busy 状态、匹配分页和当前索引。
- 只接受与当前请求和 revision 一致的结果。

`EditorSession` 对搜索结果的处理

- 监听文档变化并决定是否防抖重搜。
- 调用 `SearchService`，校验并写入 `SearchState`。
- 当前匹配需要显示时，调用光标/视口能力。
- 替换时将匹配范围交给 `EditCoordinator`；搜索类不调用编辑类。

### 4.6 存储和资源控制

`ResourceBudget`

- 工作区级记账器，汇总所有会话的文档存储和撤销历史。
- 编辑前执行保守峰值准入；会话关闭时释放其记账。
- 它统计编辑器可控分配，不声称等于操作系统 RSS。

`StorageMaintenance`

- 唯一的存储维护策略拥有者。
- 汇总 piece 数量和被淘汰历史量，决定前台小文档压缩或后台大文档压缩。
- 负责空闲定时器、取消、并发状态、revision 校验和结果采纳。
- 后台压缩前向 `ResourceBudget` 申请峰值空间。

`StorageCompactor`

- 将 `TextSnapshot` 纯计算为紧凑 chunks。
- 不访问实时文档；支持取消。

## 5. 主要调用链

### 5.1 打开文件

```text
QML
→ EditorWorkspace::openFile(QString)
→ WorkspaceFileCoordinator::startLoad
→ DocumentIO::loadFileAsync(operationId, path)
→ AsyncTaskService
→ LoadResult(operationId)
→ WorkspaceFileCoordinator::loadFinished
→ EditorWorkspace::handleLoadFinished
→ EditorSession::initialize
→ DocumentModel::initialize
```

只有 `EditorWorkspace` 决定成功结果是否变成新窗口。

### 5.2 键盘输入

```text
EditorViewItem
→ InputController::keyPress
→ InputIntent::InsertText
→ EditorSession::handleInputIntent
→ EditorController::insertText
→ EditCoordinator::insertText
→ InsertTextCommand/ReplaceSelectionCommand::redo
→ DocumentModel::replace
→ EditResult
→ EditorController::applyEditResult
→ EditorCursor + LayoutEngine + repaint
```

`EditorController::editApplied` 同时通知 `StorageMaintenance` 检查维护条件。

### 5.3 撤销与恢复

```text
EditorSession
→ EditorController::undo/redo
→ EditCoordinator::undo/redo
→ UndoManager
→ EditCommand::undo/redo(DocumentModel&)
→ EditResult
→ EditorController 处理光标建议和重绘
```

### 5.4 查找

```text
QML
→ EditorSession::findText
→ createSearchSnapshot
→ SearchService::requestSearch
→ SearchEngine::search (background)
→ SearchResult
→ EditorSession::handleSearchResult
→ SearchState::applyResult
→ EditorSession 选择并显示当前匹配
```

### 5.5 替换

```text
EditorSession 从 SearchState 读取当前匹配
→ EditorController::replaceRange/replaceRanges
→ EditCoordinator
→ EditCommand
→ DocumentModel
→ EditResult
→ EditorSession 决定增量修正搜索结果或重新搜索
```

搜索层只提供结果，不导航、不选择、不编辑。

## 6. 大文件策略

- UI 线程只绘制可见行和可见列。
- 文档读取优先使用 span/chunk/TextSlice，禁止日常操作调用 `allText()`。
- 搜索和保存快照共享底层 QString 数据，后台任务携带 revision。
- 搜索最多保存一页匹配，避免单字符查询生成百万对象。
- `replaceAll` 使用单个批量命令并限制匹配数量。
- 撤销历史按估算字节裁剪；大命令有额外安全上限。
- PieceTable 压缩在空闲期后台执行，实时编辑会取消过期压缩。
- 打开文件、编辑和压缩都经过资源预算检查。

## 7. 当前非目标

以下内容不应在近期改动中提前引入：

- NC AST、语义模型、诊断引擎、错误提示控制器。
- 单窗口多光标。
- 同一文档被多个窗口共享。
- 插件化语言服务。

这些能力未来应建立在当前稳定的文档只读接口、`ChangeSet`、revision 和可见区渲染边界之上，而不是现在创建空壳类。
