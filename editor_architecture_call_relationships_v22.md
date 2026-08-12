# BigNCFileEditor 架构与调用关系 V22

V22 是当前实现的架构基准。V21 及更早版本保留为历史记录。

本版本重新收敛编辑器交互链，重点解决选择手势、输入组件、焦点和任务门禁相互耦合的问题。文档存储、撤销恢复、搜索和文件任务的主体关系保持不变。

## 1. 顶层结构

```mermaid
flowchart TD
    QML["QML 视图与交互"]
    Workspace["EditorWorkspace"]
    Session["EditorSession"]
    Cursor["EditorCursor"]
    WindowModel["EditorLineWindowModel"]
    Document["DocumentModel"]
    Storage["PersistentRope"]
    History["UndoManager"]
    Find["CurrentFindSession"]
    Tasks["WorkspaceTaskManager"]

    QML -->|"文件与窗口命令"| Workspace
    Workspace -->|"创建、替换、激活"| Session
    QML -->|"编辑与光标命令"| Session
    Session --> Cursor
    Session --> WindowModel
    Session --> Document
    WindowModel -->|"只读文本与选区投影"| QML
    Document --> Storage
    Document --> History
    Workspace --> Find
    Find --> Tasks
    Find -->|"FindTarget 接口"| Session
```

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
  |- EditorLineWindowModel
  |- TextDecorationStore
  `- SessionFindTarget

EditorPane.qml
  |- editorFontPixelSize
  |- FloatingActionMenu
  `- EditorLineView.qml
      |- 有界 ListView
      |- 只读 TextEdit delegates
      `- 唯一常驻 activeEditor TextEdit
```

每个 `EditorPane` 与一个 `EditorSession` 一一对应。字体大小属于 Pane；直接拖动选择是 `EditorLineView` 的固定手势规则，不需要额外状态。

## 3. 交互状态与规则

### 3.1 命令可用性

`EditorSession::enabled` 只表示该 Session 当前是否接受用户命令：

- 只有活动 Session 为 enabled。
- Workspace 耗时任务运行时所有 Session 均 disabled。
- disabled 不控制 QML 输入组件的创建、销毁、可见性或焦点。
- `activeEditor` 在 disabled 时保持可见，仅切换为 `readOnly`。

### 3.2 指针选择手势

选择是 `EditorLineView` 的固定交互规则，不再存在模式开关：

- 鼠标或单指按下时设置 Cursor 锚点。
- 保持按下并移动时扩展选区，未移动的普通点击只移动 Cursor。
- 松开后选区由 Cursor 保留；下一次普通点击自然清除旧选区。
- Pane 失活或绑定新 Session 时清除对应 Cursor 选区。
- 手势规则不禁止键盘输入，不决定 TextEdit 是否存在，也不进入 DocumentModel。

### 3.3 Cursor 状态

`EditorCursor` 是光标位置和选区的唯一状态来源：

- QML 不保存第二份业务选区。
- `EditorSession::setCursorAtLineColumn(..., extend)` 将明确的移动或扩展请求交给 Cursor。
- 方向键不使用 Extend，因此会按 Cursor 规则折叠已有选区。
- 文档编辑成功后，Command 结果一次性更新 Cursor。

### 3.4 键盘焦点

焦点由 QML 根据显式用户行为管理：

- Pane 激活、点击编辑区或选择拖动结束时，编辑区请求焦点。
- 查找框或对话框取得焦点后，后台任务状态变化不能抢回焦点。
- `enabled` 和 `visible` 变化不隐式决定焦点。

## 4. 编辑链路

普通字符和输入法提交：

```text
activeEditor TextEdit
  -> textChanged
  -> EditorSession::submitActiveLineText(previous, next, column)
  -> 计算最小行内文本差分
  -> 若 Cursor 有选区：用差分中的插入文本替换整个选区
  -> 若 Cursor 无选区：提交行内差分
  -> EditCommand::replace()
  -> DocumentModel::execute()
  -> UndoManager::execute()
  -> DocumentModel::applyCommand()
  -> EditorSession::finishEdit()
  -> EditorCursor + EditorLineWindowModel
  -> activeEditor 同步规范文本和 Cursor
```

回车、Backspace 和 Delete：

```text
QML 键盘事件或 TextEdit 原生编辑
  -> EditorSession::insertLineBreak / deleteBackward / deleteForward
  -> 读取 EditorCursor 当前选区
  -> 有选区时替换整个选区
  -> 无选区时操作相邻字符
  -> 同一 EditCommand / DocumentModel / UndoManager 链路
```

所有编辑入口遵循同一规则：编辑对象由 Cursor 当前选区决定，指针是否正在拖动不参与编辑判定。

## 5. 鼠标选择链路

```text
MouseArea pressed / moved
  -> pressed 将像素坐标映射为行列并设置 Cursor 锚点
  -> 按住移动时再次映射行列并请求 Extend
  -> EditorSession::setCursorAtLineColumn(line, column, extend)
  -> EditorCursor::setPosition(Move / Extend)
  -> EditorLineWindowModel 投影视口附近选区
  -> QML 使用 TextEdit.positionToRectangle() 绘制高亮
```

跨行选区中的换行符通过 `selectionIncludesNewline` 明确投影。空行只有在其换行符确实落入半开选区 `[start,end)` 时绘制一个字符格宽的高亮。

## 6. 视图与几何

`EditorLineWindowModel` 只负责纵向虚拟窗口和有限行数据：

- 全文范围内的虚拟 `scrollY`。
- 可见行和约两屏缓存行。
- 行文本、行号、Cursor 列、选区和装饰投影。
- 归一化纵向滚动位置、比例和状态栏摘要。

QML 原生 TextEdit 是字符几何的唯一来源：

- `positionAt()`：像素位置到列。
- `positionToRectangle()`：文本范围到高亮矩形。
- `cursorRectangle`：活动 Cursor 的水平可见性。
- `contentWidth`：当前窗口的水平滚动范围。

## 7. 搜索链路

```text
FindReplaceDialog
  -> CurrentFindSession
  -> WorkspaceTaskManager
  -> SearchEngine
  -> CurrentFindSession
  -> FindTarget / SessionFindTarget
  -> EditorCursor、TextDecorationStore 或编辑命令
```

搜索任务会暂时禁用文档命令，但不会销毁 `activeEditor` 或改变查找输入框焦点。

## 8. 文件与任务链路

```text
QML 文件动作
  -> EditorWorkspace
  -> 脏文档确认状态机
  -> WorkspaceTaskManager
  -> DocumentIO
  -> LoadedDocument / SaveResult
  -> EditorSession
```

`WorkspaceTaskManager` 只负责执行、串行、取消和完成通知，不持有搜索或 IO 业务算法。

## 9. 固定边界

1. `PersistentRope` 只负责文本存储，不依赖 QObject、QML、字体、视口或任务。
2. `DocumentModel` 是正文修改和 Undo/Redo 的唯一入口。
3. `EditCommand` 描述文本变化，不直接修改文档。
4. `EditorCursor` 是 Cursor 与选区状态的唯一修改入口。
5. `EditorSession` 校验并协调明确的编辑、导航和菜单命令，不保存视图模式。
6. `EditorLineWindowModel` 只投影有界行窗口，不处理键盘焦点或编辑规则。
7. QML 管理像素几何、选择手势、字体大小和焦点，不直接修改 DocumentModel。
8. `CurrentFindSession` 通过抽象 `FindTarget` 使用编辑器能力，不依赖具体 QML。

## 10. 维护规则

- 不允许用 `session.enabled` 控制 `activeEditor` 的创建、销毁或可见性。
- 不允许重新增加控制用户能否拖动选择的模式开关。
- 不允许任务完成信号无条件调用 `forceActiveFocus()`。
- 不允许 QML 在 Cursor 仍有全局选区时用 TextEdit 临时光标覆盖 Cursor。
- 不允许普通字符、输入法、回车和删除定义互相冲突的选区替换规则。
- 不为显示完整文档而扩大 QML 模型；行窗口规模必须与视口相关。
- Parser 当前保持未接入状态，NC 解析不属于本阶段。
