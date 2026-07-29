# BigNCFileEditor 架构与调用关系 V20

V20 是当前实现的架构基准。V19 及更早版本保留为历史记录。

本版本只重构显示和输入边界，不改变 Workspace、搜索、文档、Command
和任务管理的主体关系：

- 删除 `EditorViewItem`、`RenderFrame` 和 `Renderer`。
- QML 使用原生 `ListView`、`TextEdit` 和 Qt Quick 场景图。
- `EditorLineWindowModel` 只暴露视口附近约两屏的行，不暴露完整文档。
- `EditorViewLayout` 收敛为视口和滚动状态，不再生成字符排版快照。
- 输入法预编辑、字形选择和光标绘制由 Qt 原生 `TextEdit` 负责。
- 单行限制为 16,384 个 QChar，超限加载或编辑被原子拒绝。

## 1. 总体结构

```mermaid
flowchart TD
    QML["QML<br/>EditorPane / EditorLineView"]
    List["ListView + 只读 TextEdit delegates<br/>有界行显示"]
    Input["唯一活动 TextEdit<br/>键盘与输入法"]
    Workspace["EditorWorkspace<br/>窗口与文件动作"]
    Find["CurrentFindSession<br/>查询、结果窗口与导航"]
    Target["FindTarget<br/>查找能力接口"]
    Session["EditorSession<br/>单视图交互协调"]
    Window["EditorLineWindowModel<br/>两屏行投影"]
    Viewport["EditorViewLayout<br/>视口与滚动状态"]
    Decorations["TextDecorationStore<br/>搜索与预留语义装饰"]
    Tasks["WorkspaceTaskManager<br/>串行耗时任务"]
    Search["SearchEngine<br/>同步搜索算法"]
    IO["DocumentIO<br/>同步分块 IO"]
    Cursor["EditorCursor<br/>位置与选区"]
    Document["DocumentModel<br/>文档聚合根"]
    Undo["UndoManager<br/>最多 50 条历史"]
    Rope["PersistentRope<br/>正文与 O(1) 快照"]

    QML --> Workspace
    QML --> Find
    QML --> Session
    QML --> List
    QML --> Input
    List --> Window
    Input --> Session

    Workspace --> Session
    Workspace --> Find
    Workspace --> Tasks
    Workspace -. "任务工作函数" .-> IO

    Find --> Target
    Target -. "SessionFindTarget" .-> Session
    Find --> Tasks
    Find -. "任务工作函数" .-> Search

    Session --> Document
    Session --> Cursor
    Session --> Viewport
    Session --> Window
    Session --> Decorations
    Window --> Document
    Window --> Cursor
    Window --> Viewport
    Window --> Decorations
    Document --> Undo
    Document --> Rope
```

固定依赖规则：

1. QML 不读取完整文档，也不直接修改 `DocumentModel`。
2. `EditorLineWindowModel` 不绘制、不处理输入、不提交任务。
3. `EditorViewLayout` 不生成文本、选区矩形或绘制帧。
4. `EditorSession` 不持有搜索结果和搜索任务状态。
5. `CurrentFindSession` 只依赖 `FindTarget`，不依赖具体 Session。
6. `WorkspaceTaskManager` 不依赖 IO、搜索或编辑器业务类。
7. `DocumentIO` 和 `SearchEngine` 不创建线程、不保存任务状态。
8. `DocumentModel` 是唯一正文修改入口，Undo 历史与正文同属文档。
9. `PersistentRope` 不依赖 QObject、QML、字体、视口或任务。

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
  |- EditorLineWindowModel
  |- TextDecorationStore
  `- SessionFindTarget

EditorPane.qml
  `- EditorLineView.qml
      |- ListView
      |   `- 只读 TextEdit delegates
      `- 唯一活动 TextEdit
```

每个 `EditorPane` 与一个 `EditorSession` 一一对应。Workspace 同一时刻只
启用一个 Session。QML 对 Session 和行模型只做非拥有引用。

## 3. 显示窗口

`EditorLineWindowModel` 是 C++ 文档与 QML `ListView` 之间的有界投影：

- 行数约为 `visibleLineCount * 2 + 2`。
- 窗口围绕第一可见行保留前后缓冲。
- 每行只包含行号、纯文本、搜索区间、当前行状态和局部选区。
- 全局 offset 只在 C++ 中换算，QML 不持有完整正文。
- 5,000,000 行文档与 100 行文档使用相同数量级的 delegate。

虚拟纵向滚动仍以整个文档为范围。`EditorViewLayout` 保存全局 `scrollY`，
行模型将其映射为局部 `contentY`：

```text
localContentY = globalScrollY - windowStartLine * lineHeight
```

因此 `ListView` 的 content 高度始终有界，而外部归一化滚动条仍能准确
到达文档的 0% 到 100%。

## 4. 输入和坐标

活动窗口只有一个可写 `TextEdit`。它覆盖 Cursor 所在行：

1. Session 提供活动行文本和局部 Cursor/选区状态。
2. `TextEdit` 使用 Qt 原生输入法、字形排版、光标和预编辑绘制。
3. 文本变化后 QML 调用 `applyActiveLineEdit(previous, next, column)`。
4. Session 计算最小前缀/后缀差异并创建 `EditCommand`。
5. `DocumentModel` 原子校验并执行；失败时 QML 恢复已接受文本。

鼠标命中使用 delegate 内只读 `TextEdit.positionAt()`，再调用
`setCursorAtLineColumn()`。搜索和选区背景使用同一 `TextEdit` 的
`positionToRectangle()` 取得横坐标，并由 QML 绘制满行高矩形。模型始终
提供纯文本，不生成或传递 HTML。这避免 C++ 与 Qt Quick 各维护一套字符
宽度、中文排版和输入法坐标。

被禁用的 Ctrl/Alt/Meta 文档快捷键、Shift 导航选区快捷键以及系统剪贴板
组合键在活动 `TextEdit` 的 Keys 处理器中直接消费。带 Shift 的普通文本
输入仍由 `TextEdit` 处理。多选只能由长按菜单开启，再通过鼠标拖动形成。

## 5. 编辑链路

普通输入：

```text
TextEdit.textChanged
  -> EditorSession::applyActiveLineEdit()
  -> EditorSession::replaceRange()
  -> EditCommand::replace()
  -> DocumentModel::execute()
  -> UndoManager::execute()
  -> DocumentModel::applyCommand()
  -> EditorSession::finishEdit()
  -> Cursor / viewport / line-window refresh
```

菜单编辑：

```text
FloatingActionMenu
  -> EditorSession::{copy,cut,paste,delete,undo,redo}()
  -> 内部尺寸与状态校验
  -> DocumentModel / EditorClipboard
```

所有限制在被调用方法内部执行，QML 不预判业务可执行性。

## 6. 搜索链路

```text
FindReplaceDialog
  -> CurrentFindSession
  -> WorkspaceTaskManager
  -> SearchEngine(TextSnapshot)
  -> CurrentFindSession 校验 revision 并保存有界结果窗口
  -> FindTarget::activateFindMatch()
  -> EditorCursor
  -> EditorSession 准备实际可见行的搜索装饰
  -> EditorLineWindowModel 返回局部匹配区间
  -> EditorLineView 使用 #457ECE 几何叠层
```

拖动选区由 QML 几何叠层使用 `#00472E`，搜索匹配使用 `#457ECE`。
文字始终由纯文本 `TextEdit` 绘制，背景层不改变或包装正文。

## 7. 线程模型

- Workspace、Session、Cursor、ViewLayout、LineWindowModel 和所有 QML
  对象属于 GUI 线程。
- Qt Quick threaded render loop 只消费 Qt Quick 场景图节点。
- 不再有 Render Thread 回调 C++ 文档、字体或 Session 的路径。
- 加载、保存和搜索工作函数只在线程池中操作值对象、快照和任务上下文。
- 任务完成结果回到提交者线程后再校验并应用。

因此无需设置 `QSG_RENDER_LOOP=basic`，默认 threaded 模式是受支持路径。

## 8. 固定边界

- 原始文件：100 MiB。
- 解码后文档：48 Mi QChars。
- 单行：16,384 QChars。
- 总行数：5,000,000。
- Rope 节点：100,000。
- 单次交互和内部剪贴板：524,288 QChars。
- Undo/Redo 历史：最多 50 条 Command。
- 编辑窗口：最多四个。

加载时 `DocumentIO` 跨解码块累计行长度；编辑时 `DocumentModel` 只检查
受影响候选行。任何超限操作都不会改变正文、Cursor 或 Undo 历史。

## 9. 已删除的兼容面

以下类型不再属于运行时或构建输入：

- `EditorViewItem`
- `RenderFrame`
- `Renderer`
- C++ 输入法预编辑状态
- C++ 字符命中、选区矩形和可见行绘制快照

架构测试会检查这些类型没有重新进入运行时构建，并检查
`EditorLineWindowModel` 不依赖 Qt Quick 绘制类。
