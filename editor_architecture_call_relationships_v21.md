# BigNCFileEditor 架构与调用关系 V21

V21 是当前实现的架构基准。V20 及更早版本保留为历史记录。

本版本完成 Qt Quick 原生行窗口重构的第二阶段：

- 删除 `EditorViewLayout`。
- `EditorLineWindowModel` 统一管理纵向虚拟窗口和有界行投影。
- QML `TextEdit` 统一管理字符宽度、光标矩形和水平几何。
- `EditorSession` 不再转发像素滚动和视口状态。
- 文档、Command、Undo、Workspace、搜索任务和文件任务主体关系保持不变。

## 1. 顶层结构

```mermaid
flowchart TD
    View["QML 视图层"]
    Workspace["EditorWorkspace"]
    Session["EditorSession"]
    Document["文档核心"]
    Services["工作区服务"]

    View -->|"文件和窗口操作"| Workspace
    Workspace -->|"创建、替换、激活"| Session
    View <-->|"读取状态 / 提交编辑命令"| Session
    Session -->|"命令和文本读取"| Document
    Workspace --> Services
    Services -->|"任务结果"| Workspace
    Services -->|"搜索导航和替换"| Session
```

顶层模块与实现类对应如下：

| 模块 | 实现 |
| --- | --- |
| QML 视图层 | `EditorPane`、`EditorLineView`、`ListView`、`TextEdit` |
| 工作区 | `EditorWorkspace` |
| 单窗口编辑器 | `EditorSession`、`EditorCursor`、`EditorLineWindowModel`、`TextDecorationStore` |
| 文档核心 | `DocumentModel`、`EditCommand`、`UndoManager`、`PersistentRope` |
| 工作区服务 | `CurrentFindSession`、`SearchEngine`、`DocumentIO`、`WorkspaceTaskManager` |

`SessionFindTarget` 是 `FindTarget` 到 Session 能力的内部适配器，不作为
顶层业务模块。`PersistentRope` 和 `UndoManager` 是 `DocumentModel`
内部实现，不直接暴露给 QML。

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
  `- EditorLineView.qml
      |- 有界 ListView
      |- 只读 TextEdit delegates
      `- 唯一活动 TextEdit
```

每个 `EditorPane` 与一个 `EditorSession` 一一对应。Workspace 同一时刻
只启用一个 Session。QML 对 Session 和行模型只做非拥有引用。

## 3. 固定边界

1. QML 管像素坐标、原生文字布局、输入法和水平滚动。
2. `EditorLineWindowModel` 管纵向虚拟窗口和有限行数据。
3. `EditorSession` 管用户命令、交互门禁和编辑结果协调。
4. `DocumentModel` 是唯一正文修改入口。
5. `EditorCursor` 是唯一光标和选区状态修改入口。
6. `CurrentFindSession` 不依赖具体 `EditorSession`。
7. `WorkspaceTaskManager` 不依赖 IO、搜索或编辑器业务算法。
8. `PersistentRope` 不依赖 QObject、QML、字体、视口或任务。

禁止在 Session 和 Presentation 层重新引入 `QFontMetrics`、`QTextLayout`、
`QPainter` 或 Qt Quick 绘制对象。

## 4. 纵向窗口

`EditorLineWindowModel` 读取 `TextDocumentReader` 和 `EditorCursor`，保存：

- QML 传入的视口高度和行高。
- 全文范围内的虚拟 `scrollY`。
- 第一和最后可见行。
- 约两屏的行窗口和局部 `contentY`。
- 归一化纵向滚动位置、比例和状态栏摘要。
- 活动行文本、Cursor 列和活动行局部选区。

```text
maximumScrollY =
    lineCount * lineHeight - viewportHeight

localContentY =
    globalScrollY - windowStartLine * lineHeight
```

模型对 `scrollY` 进行夹取，因此顶部为 0%，底部可以准确到达 100%。
Cursor 变化后，模型只调整纵向窗口以保证 Cursor 所在行可见，不计算
光标的水平矩形。

模型行数约为 `visibleLineCount * 2 + 2`。五百万行文档和一百行文档的
delegate 数量处于同一数量级。

## 5. QML几何

`EditorLineView.qml` 是像素几何的唯一来源：

- `TextEdit.positionAt()` 将鼠标位置转换为列。
- `TextEdit.positionToRectangle()` 将文本范围转换为高亮横坐标。
- `TextEdit.cursorRectangle` 保证活动光标水平可见。
- 已实例化行的 `TextEdit.contentWidth` 决定当前窗口水平范围。
- 行窗口变化后重新计算水平最大宽度并夹取水平偏移。

QML 不生成 HTML，不读取完整文档，不直接修改 `DocumentModel`。
搜索和选区只以局部字符范围从模型传入，再由对应行的原生 `TextEdit`
计算矩形。

## 6. 编辑链路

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
  -> EditorCursor + EditorLineWindowModel
  -> QML TextEdit
```

光标移动：

```text
QML 键盘或鼠标事件
  -> EditorSession 移动命令
  -> EditorCursor
  -> EditorLineWindowModel::ensureCursorLineVisible()
  -> QML 活动 TextEdit 同步
```

Session 对所有外部命令执行 `enabled`、范围、文档容量和操作尺寸检查。
QML 不预判业务操作是否可以执行。

## 7. 滚动链路

纵向滚动：

```text
QML Wheel / VerticalScrollBar
  -> EditorLineWindowModel
  -> 虚拟 scrollY
  -> 有界行窗口和 local contentY
  -> ListView delegates
```

水平滚动：

```text
QML Wheel / HorizontalScrollBar
  -> EditorLineView.horizontalOffset
  -> TextEdit x
```

水平滚动不经过 Session 或 C++ 文档层。

## 8. 搜索链路

```text
FindReplaceDialog
  -> CurrentFindSession
  -> WorkspaceTaskManager
  -> SearchEngine
  -> CurrentFindSession
  -> FindTarget / SessionFindTarget
  -> EditorCursor 或 EditorSession 替换命令
```

可见高亮链路：

```text
EditorLineWindowModel::visibleLineRangeChanged
  -> SessionFindTarget::prepareVisibleDecorations
  -> SearchEngine::findInRange
  -> TextDecorationStore
  -> EditorLineWindowModel
  -> QML positionToRectangle
```

可见高亮只扫描有限行窗口。全局搜索结果、导航序号、缓存窗口和任务状态
仍由 `CurrentFindSession` 管理。

## 9. 文件和任务

```text
QML 文件动作
  -> EditorWorkspace
  -> 脏文档确认状态机
  -> WorkspaceTaskManager
  -> DocumentIO
  -> LoadedDocument / SaveResult
  -> EditorSession
```

`DocumentIO` 和 `SearchEngine` 是同步、无状态算法。线程、取消和完成回调
统一由 `WorkspaceTaskManager` 管理，当前同一时间最多执行一个耗时任务。

## 10. 维护规则

- 不为显示完整文档而扩大 QML 模型。
- 不在 C++ 中重新计算字形宽度或 Cursor 像素矩形。
- 不让 QML 直接操作 Cursor、DocumentModel 或 UndoManager。
- 不让任务管理器持有 SearchEngine 或 DocumentIO 业务依赖。
- 新的语法、诊断和搜索高亮统一写入 `TextDecorationStore`。
- Parser 当前保持未接入状态，NC 解析不属于本阶段。
