# BigNCFileEditor 架构与调用关系 V19

V19 是当前实现的架构基准。V18 及更早版本继续作为设计演进记录保留。

本版本的核心变化是将搜索运行状态和搜索导航从 `EditorSession` 中抽离：

- `EditorWorkspace` 持有唯一的 `CurrentFindSession`。
- `CurrentFindSession` 绑定抽象 `FindTarget`，不依赖具体编辑器实现。
- `EditorSession` 只通过私有 `SessionFindTarget` 适配文档、Cursor、布局和编辑能力。
- `SearchState` 被删除，查询、匹配窗口和任务状态统一属于当前查找会话。
- `SearchEngine` 的请求和结果不再携带业务层 request ID。
- 查找对话框只与 `CurrentFindSession` 交互。

## 1. 总体结构

```mermaid
flowchart TD
    QML["QML 界面"]
    View["EditorViewItem<br/>输入和帧发布"]
    Workspace["EditorWorkspace<br/>窗口和文件动作"]
    Find["CurrentFindSession<br/>当前查询、结果和导航"]
    Target["FindTarget<br/>编辑器查找能力接口"]
    Session["EditorSession<br/>单视图交互协调"]
    Tasks["WorkspaceTaskManager<br/>唯一耗时任务执行器"]
    Search["SearchEngine<br/>同步搜索算法"]
    IO["DocumentIO<br/>同步分块 IO 算法"]
    Document["DocumentModel<br/>文档聚合根"]
    Undo["UndoManager<br/>最多 50 条历史"]
    Rope["PersistentRope<br/>正文和 O(1) 快照"]
    Cursor["EditorCursor<br/>光标和选区"]
    Layout["EditorViewLayout<br/>视口和坐标映射"]
    Decorations["TextDecorationStore<br/>可见语义装饰"]
    Frame["RenderFrame<br/>不可变帧数据"]
    Renderer["Renderer<br/>纯绘制"]

    QML --> Workspace
    QML --> View
    QML --> Find
    Workspace --> Session
    Workspace --> Find
    Workspace --> Tasks
    View --> Session

    Find --> Target
    Target -. "SessionFindTarget" .-> Session
    Find --> Tasks
    Find -. "工作函数" .-> Search
    Workspace -. "工作函数" .-> IO

    Session --> Document
    Session --> Cursor
    Session --> Layout
    Session --> Decorations
    Document --> Undo
    Document --> Rope

    Session --> Frame
    Frame --> View
    View --> Renderer
```

固定依赖规则：

1. `WorkspaceTaskManager` 不依赖 IO、搜索或编辑器业务类。
2. `DocumentIO` 和 `SearchEngine` 不创建线程、不保存任务状态。
3. 谁提交任务，谁校验并处理任务结果。
4. `CurrentFindSession` 只依赖 `FindTarget`，不依赖 `EditorSession`。
5. `EditorSession` 不拥有搜索任务和搜索结果状态。
6. `Renderer` 不访问 Document、Cursor、Search、Layout 或 Session。
7. `PersistentRope` 不依赖 QObject、视口、字体、任务或业务状态。

## 2. 所有权

```text
EditorWorkspace
  |- WorkspaceTaskManager
  |- EditorClipboard
  |- CurrentFindSession
  `- 0..4 EditorSession

EditorSession
  |- DocumentModel
  |   |- PersistentRope
  |   `- UndoManager
  |- EditorCursor
  |- EditorViewLayout
  |- TextDecorationStore
  |- ParserService（结构保留，当前关闭）
  `- SessionFindTarget
```

`CurrentFindSession` 通过 `QPointer<FindTarget>` 非拥有地绑定当前目标。
Session 销毁时 Target 先销毁，查找会话收到 `destroyed` 信号后取消任务、
清空状态并关闭对话框。后台任务持有 Rope 快照，不访问已经销毁的 Session。

## 3. EditorWorkspace

Workspace 负责：

- 管理最多四个 Session 和唯一活动 Session。
- 执行新建、打开、打开更多、保存、替换当前窗口和关闭的产品语义。
- 持有内部剪贴板、任务管理器和当前查找会话。
- 在活动窗口变化、窗口替换或关闭前结束旧查找。
- 耗时任务期间禁用所有 Session 和侧栏入口。

Workspace 不负责：

- 执行搜索算法。
- 保存匹配结果。
- 移动 Cursor 或生成搜索高亮。
- 修改正文或撤销历史。

开始查找的入口为：

```cpp
bool EditorWorkspace::beginFind();
```

它只校验 Workspace 状态并把活动 Session 的 `FindTarget` 绑定到
`CurrentFindSession`。对话框随后直接调用查找会话。

## 4. FindTarget

`FindTarget` 是编辑器向查找功能提供的最小能力接口：

```cpp
TextSnapshot createFindSnapshot() const;
int findRevision() const;
int findAnchorOffset() const;
bool isFindAvailable() const;

void updateFindPresentation(...);
bool activateFindMatch(...);
void clearFindPresentation();

bool replaceFindMatch(...);
bool replaceAllFindMatches(...);
```

它还发出：

```cpp
documentChanged(const DocumentChange&, int revision);
errorOccurred(EditorErrorCode);
```

接口使用 offset、revision、快照和匹配值对象，不暴露 Document、Cursor、
Layout 或 Session 指针。未来其他文本视图只要实现该接口，也可以复用
同一个查找对话框和查找协调逻辑。

## 5. SessionFindTarget

`SessionFindTarget` 是 `EditorSession.cpp` 内的私有适配器。它负责：

- 从 Document 创建只读 Rope 快照。
- 返回当前 revision 和 Cursor offset。
- 把当前匹配交给 Cursor，并要求布局显示该位置。
- 把替换请求转回 Session 的统一编辑入口。
- 只为当前可见范围计算搜索装饰。
- 文档变化时立即清除旧搜索装饰并通知查找会话。

它不保存完整匹配列表，不提交后台任务，也不决定上一个或下一个。
该类型不进入 `EditorSession.h` 的公开接口。

## 6. CurrentFindSession

当前查找会话负责：

- 当前 query、revision、精确匹配总数和当前序号。
- 最多 1000 项的有界匹配窗口。
- 上一个、下一个和跨缓存边界的方向搜索。
- 一个运行中任务和一个“最新请求”。
- 取消、目标销毁、目标切换和过期结果丢弃。
- 替换前的 revision 与匹配内容复核。
- 文档变化后的立即失效和防抖刷新。

它不负责：

- 读取 Session 私有对象。
- 执行文本搜索算法。
- 直接修改文档、Cursor、布局或渲染数据。
- 创建线程。

搜索结果必须同时满足以下条件才可应用：

```text
目标仍存在
且任务未取消
且 generation 等于当前代次
且 query 等于当前查询
且结果 revision 等于当前 revision
且目标当前 revision 未变化
```

这组条件替代业务层 request ID。`generation` 只属于查找会话内部，
`SearchRequest` 和 `SearchResult` 保持为纯算法值对象。

## 7. 搜索调用链

首次查找：

```text
FloatingActionMenu
  -> EditorWorkspaceView::findRequested()
  -> EditorWorkspace::beginFind()
  -> CurrentFindSession::bindTarget()
  -> FindReplaceDialog::open()
  -> CurrentFindSession::findText()
  -> FindTarget::createFindSnapshot()
  -> WorkspaceTaskManager::submit<SearchResult>()
  -> SearchEngine::findAll()
  -> CurrentFindSession::handleSearchResult()
  -> FindTarget::updateFindPresentation()
  -> FindTarget::activateFindMatch()
  -> EditorCursor::selectRange()
  -> EditorViewLayout::updateVisibleRange()
  -> EditorSession::frameInvalidated()
```

跨越 1000 项缓存边界：

```text
FindReplaceDialog
  -> CurrentFindSession::findNext()/findPrevious()
  -> CurrentFindSession::startDirectionalSearch()
  -> SearchEngine::findWindow()
  -> 新的有界匹配窗口
  -> FindTarget::activateFindMatch()
```

因此用户从第 1000 项继续点击下一项时不会越界，也不会把全部匹配保存在
内存中；查找会话按方向装入下一段窗口，同时保留精确的全局序号。

## 8. 编辑期间的搜索一致性

不对 50 MiB 或 100 MiB 文档维护同步增量匹配树。当前策略优先保证结果
正确、边界简单和交互可预期：

```text
DocumentModel::changed()
  -> SessionFindTarget::documentChanged()
  -> CurrentFindSession::handleDocumentChanged()
  -> 立即取消旧任务
  -> 立即清空旧匹配总数和当前项
  -> 立即清除旧可见高亮
  -> 状态显示“更新中...”
  -> 250 ms 防抖
  -> 对新 revision 创建快照并重新搜索
```

旧结果即使晚到，也会因 generation 或 revision 不一致被丢弃。连续输入只
触发最后一次刷新。后台搜索运行时 Workspace 的唯一任务策略会锁定编辑，
因此一个搜索快照不会和后续修改并行竞争同一 Session 状态。

## 9. 替换调用链

替换属于编辑，不属于 `SearchEngine`：

```text
FindReplaceDialog
  -> CurrentFindSession::replaceCurrent()/replaceAll()
  -> 校验 query、revision、匹配和固定操作限制
  -> FindTarget::replaceFindMatch()/replaceAllFindMatches()
  -> EditorSession::replaceRange()/replaceRanges()
  -> EditCommand
  -> DocumentModel::execute()
  -> UndoManager::execute()
  -> DocumentModel::applyCommand()
  -> PersistentRope::replaced()
  -> EditResult
  -> EditorSession::finishEdit()
  -> FindTarget::documentChanged()
  -> CurrentFindSession 重新搜索
```

搜索类只决定“当前是哪一项”；真正的文档修改仍全部经过 Command 和
DocumentModel，因此替换与普通编辑共享限制、撤销和错误处理。

## 10. 编辑、布局与渲染

普通编辑链：

```text
EditorViewItem / QML
  -> EditorSession 最终命令
  -> 读取 EditorCursor 状态
  -> 构造 EditCommand
  -> DocumentModel::execute()
  -> UndoManager::execute()
  -> DocumentModel::applyCommand()
  -> PersistentRope::replaced()
  -> EditResult
  -> EditorSession::finishEdit()
```

`EditorViewLayout` 负责字体、视口、滚动、可见行、坐标转换和有界布局缓存。
`EditorSession` 把布局快照、Cursor、可见装饰和输入法状态组成不可变
`RenderFrame`。`EditorViewItem` 在 GUI 线程发布帧，Renderer 只消费帧：

```cpp
void Renderer::paint(QPainter&, const RenderFrame&) const;
```

## 11. 任务和错误边界

`WorkspaceTaskManager` 当前固定一个工作线程，并拒绝并行的第二个耗时任务。
加载、保存和搜索都提交无状态 callable。取消只设置取消标志；工作函数真正
结束后，任务才从 busy 状态退出。

业务层使用 `EditorErrorCode`。稳定用户文案由 `EditorErrorUtil` 映射到
状态栏。生产源码不得使用 `Q_ASSERT`、`qFatal`、`Q_UNREACHABLE`、
`std::abort` 或 `std::terminate` 维护运行时不变量。

## 12. 最近文件与窗口切换

`EditorWorkspace` 持有运行期共享的 `recentFilePaths`，最多记录五个成功打开或
另存为的规范化文件路径，不做跨进程持久化。`EditorSession` 不保存最近文件状态，
QML 下拉列表也不直接执行文件 IO。

```text
RecentFileComboBox::fileSelected(path)
  -> EditorWorkspace::switchSessionFile(index, path)
  -> 已在其他窗口打开：setActiveIndex(existingIndex)
  -> 当前窗口需要替换：requestWorkspaceOperation(ReplaceWithFile)
  -> 脏文档或未命名文档：保存 / 放弃 / 取消
  -> WorkspaceTaskManager::submit<LoadResult>()
  -> DocumentIO::loadFile()
  -> EditorWorkspace::handleLoadFinished()
  -> replaceSession()
  -> recordRecentFile()
```

旧 Session 只在目标文件成功加载并创建新 Session 后销毁。保存、加载失败或取消时，
旧文档、Cursor、Undo 历史和脏状态保持不变。另存为路径不得覆盖本次切换的目标文件。

## 13. 固定限制

- C++14、Qt 5.15.1。
- 原始文件最大 100 MiB。
- 解码后正文最大 48 Mi QChars。
- 最大 5,000,000 行。
- Rope 最大 100,000 个节点。
- 单次交互操作最大 524,288 QChars。
- 内部剪贴板最大 524,288 QChars。
- Undo/Redo 总计最多 50 条 Command。
- Workspace 最多四个 Session。
- 当前最多一个耗时任务。
- 查询长度和替换数量使用 `EditorLimits` 固定编译值。

ParserService 和语法装饰结构继续保留，但当前不接入活动渲染链路。NC
解析、多光标和同一文档多窗口共享不属于当前阶段。

## 14. 架构验证

架构测试固定检查：

- Renderer 不重新依赖业务对象。
- TaskManager 不依赖 DocumentIO、SearchEngine 或 Session。
- `CurrentFindSession` 不依赖具体 EditorSession、Document、Cursor 或布局。
- `EditorSession` 不重新保存搜索任务、查询或结果状态。
- SearchEngine 请求和结果不重新引入业务 request ID。
- Session 不重新持有 UndoManager。
- PersistentRope 不引入 QObject、字体、布局或任务依赖。
- 生产源码不包含进程终止式断言。
