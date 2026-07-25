# Qt 5 大文件编辑器架构说明 v9

## 1. 本版目标

V9 保留 V8 的固定资源边界和唯一耗时任务规则，重点收敛存储压缩职责：

- 删除 `StorageMaintenance` 和 `StorageCompactor`。
- `PieceTable` 判断自身是否需要整理并实现物理存储重排。
- `EditorSession` 负责压缩定时、任务门禁、异步执行、取消和结果处理。
- 压缩期间允许活动 Session 编辑，过期结果由取消标志、Document Revision 和 Storage Generation 拒绝。
- `PieceTable` 保持纯 C++ 数据结构，不继承 QObject，不发信号，也不依赖 Session、Undo、线程池或 Workspace。

固定限制继续由 `EditorLimits` 提供：原始文件 100 MiB、共享正文额度 400 MiB、单次交互操作 1 MiB、最多 5,000,000 行、Undo/Redo 合计最多 50 条。

## 2. 总体结构

```mermaid
flowchart TB
    QML["QML / EditorViewItem"] --> Workspace["EditorWorkspace"]
    QML --> Session["EditorSession"]

    Workspace --> Gate["WorkspaceTaskGate"]
    Workspace --> Pool["AsyncTaskService: maxThreadCount=1"]
    Workspace --> Quota["WorkspaceDocumentQuota"]
    Workspace --> IO["DocumentIO"]
    Workspace --> Search["SearchService"]

    Session --> Cursor["EditorCursor"]
    Session --> Layout["EditorViewLayout"]
    Session --> Renderer["Renderer"]
    Session --> Undo["UndoManager"]
    Session --> SearchState["SearchState"]
    Session --> Document["DocumentModel"]
    Session --> Gate
    Session --> Pool

    Undo --> Command["EditCommand"]
    Command --> Document
    Document --> Buffer["TextBuffer"]
    Buffer --> Pieces["PieceTable"]
    Buffer --> Lines["LineIndex"]

    Pieces --> Hint["compactionRecommended"]
    Session -->|"查询"| Hint
    Session -->|"准备/提交压缩块"| Document
```

## 3. 压缩职责

### 3.1 PieceTable

`PieceTable` 负责存储机制：

- PieceTree 的局部替换、拆分和合并。
- Original、Add、Shared Buffer 的稳定共享所有权。
- Piece 数量、创建 Buffer 数量和实际未使用存储的碎片检测。
- 粘性的 `compactionRecommended()` 状态；失败或取消不会丢失建议。
- `prepareCompactionChunk()` 创建不超过 4 Mi 个 `QChar` 的共享 `TextSlice`。
- `commitCompactionChunk()` 完成等长物理替换并增加 Storage Generation。
- 最后一块完成后执行一次轻量 Piece 合并并重新计算碎片状态。

Piece 直接共享持有稳定 `QString` 存储对象。Piece 被删除后，不再被正文引用的存储对象自然析构；Undo 中的 `TextSlice` 仍可通过 QString 隐式共享保留所需旧数据。删除 Buffer 不需要重新编号其他 Piece，也不再在每个压缩块后全量扫描和重建 PieceTree。

### 3.2 TextBuffer与DocumentModel

`TextBuffer` 只转发 PieceTable 的压缩查询、准备、提交和完成接口，`LineIndex` 不参与物理重排。

`DocumentModel` 是文档一致性边界：

- 准备压缩块时附加当前 Document Revision。
- 提交时先校验 Document Revision，再由 PieceTable 校验 Storage Generation。
- 压缩不增加 Document Revision，不改变 dirty、行数、Cursor 或 Undo。
- 最后一块完成后发送 `storageCompacted()`，但不发送正文 `changed()`。

### 3.3 EditorSession

`EditorSession` 是压缩调度者：

- 成功处理 `EditResult` 后查询 `DocumentModel::storageCompactionRecommended()`。
- 通过 200 ms 单次定时器等待输入空闲。
- 内部申请 `HeavyTaskType::Compaction` Token；外部不预检查 Gate。
- 整个压缩序列持有同一个 Token，逐块提交到单线程 `AsyncTaskService`。
- 工作线程只接收 `PreparedStorageCompactionChunk` 和原子取消标志，不接收 Document、Session 或 PieceTable 指针。
- UI 线程回调校验 Session 生命周期、取消状态、Revision、Generation、offset 和 length 后提交。
- Session 销毁只设置取消标志；Token 由实际工作线程结束后释放。

压缩实现放在 `EditorSessionStorage.cpp`，它仍是 Session 的私有行为，不形成新的中间层服务类。

## 4. 版本与取消

Document Revision 表示逻辑正文版本；Storage Generation 表示 PieceTable 物理布局版本。

| 操作 | Document Revision | Storage Generation |
|---|---:|---:|
| 输入、删除、替换 | +1 | +1 |
| Undo、Redo | +1 | +1 |
| 提交压缩块 | 不变 | +1 |
| 搜索、渲染 | 不变 | 不变 |

压缩块携带准备时的两个版本。任一版本不匹配时提交失败且没有任何副作用。

用户在压缩期间执行有效编辑时：

```text
EditorSession 最终编辑命令
-> 完成尺寸、行数和正文额度检查
-> 设置 compaction cancelFlag
-> UndoManager -> EditCommand -> DocumentModel
-> Document Revision 与 Storage Generation 增加
-> 旧后台块返回
-> 取消或版本校验失败
-> 丢弃旧结果
-> 用户再次空闲后重新安排压缩
```

已经提交的压缩块可以保留，因为它们只改变物理存储，不改变逻辑正文。

## 5. 交互与唯一任务

任意时刻仍然最多只有一个 Load、Save、Search 或 Compaction：

- `WorkspaceTaskGate` 提供移动独占 `HeavyTaskToken`。
- `AsyncTaskService` 的线程池最大线程数固定为 1。
- 取消只设置标志，Token 必须等工作线程真正退出后释放。

交互规则：

| 任务类型 | 侧边栏 | 活动Session编辑 |
|---|---:|---:|
| Load | disabled | disabled |
| Save | disabled | disabled |
| Search | disabled | disabled，任务对话框仍可取消 |
| Compaction | disabled | enabled |

压缩期间菜单查找等新的耗时请求仍由方法内部 Gate 检查并拒绝；普通输入、删除、替换和 Undo/Redo 可以执行，并会取消当前压缩序列。

## 6. 编辑调用链

```text
EditorViewItem / 浮动菜单
-> EditorSession 最终命令
-> 读取 EditorCursor 状态
-> 创建 EditCommand
-> 检查 1 MiB、行数和 DocumentQuotaLease
-> 取消当前压缩序列
-> UndoManager::execute / undo / redo
-> EditCommand -> DocumentModel
-> TextBuffer -> PieceTable + LineIndex
-> EditResult
-> EditorSession::applyEditResult
-> 更新 Cursor、搜索、高亮和重绘
-> 查询 storageCompactionRecommended
-> 必要时重启空闲定时器
```

## 7. 压缩调用链

```text
EditorSession::considerStorageCompaction
-> DocumentModel::storageCompactionRecommended
-> TextBuffer
-> PieceTable::compactionRecommended
-> EditorSession 200 ms timer
-> WorkspaceTaskGate::tryAcquire(Compaction)
-> DocumentModel::prepareStorageCompactionChunk
-> TextBuffer
-> PieceTable::prepareCompactionChunk
-> AsyncTaskService::submit
-> worker: TextSlice::toString
-> UI callback
-> DocumentModel::commitStorageCompactionChunk
-> PieceTable::commitCompactionChunk
-> 下一块或 finishStorageCompaction
-> HeavyTaskToken析构
```

## 8. 架构不变量

- `PieceTable` 不依赖 QObject、EditorSession、UndoManager、AsyncTaskService 或 WorkspaceTaskGate。
- 后台线程不访问可变 DocumentModel、PieceTable、Cursor 或 Undo。
- 所有正文修改和压缩提交都发生在 UI 线程。
- 压缩块最大为 4 Mi 个 `QChar`，不构造第二份完整文档。
- 压缩不改变逻辑正文、LineIndex、Document Revision、dirty、Cursor 或 Undo。
- 过期压缩结果没有副作用，取消后建议状态不会丢失。
- 任意时刻最多一个耗时任务；压缩是唯一允许活动 Session 继续编辑的耗时任务。
- UndoManager 只管理 Command 和最多 50 条历史，不再向存储层报告压缩提示。

NC 语义解析、多光标和同一文档多窗口共享仍不在当前阶段。
