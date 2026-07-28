# BigNCFileEditor 架构与调用关系 V17

V17 是当前实现的架构基准。V16 及更早版本作为设计演进记录保留。
本版本延续 PersistentRope、DocumentModel、Command、Undo 和文件任务模型，
进一步收紧 GUI 线程与 Qt Quick 渲染线程的边界，并将搜索结果明确为
“精确总数 + 有界缓存窗口”。

## 1. 总体结构

```mermaid
flowchart LR
    View["QML / EditorViewItem<br/>Qt 输入与绘制适配"]
    Session["EditorSession<br/>唯一交互协调者"]

    Document["DocumentModel<br/>文本、行映射与 revision"]
    Cursor["EditorCursor<br/>position、anchor 与选区"]
    Decorations["TextDecorationStore<br/>语义装饰区间"]

    Layout["EditorViewLayout<br/>布局状态与可见行缓存"]
    Snapshot["EditorLayoutSnapshot<br/>不可变布局结果"]
    Compose["composeRenderFrame()<br/>语义转视觉"]
    Frame["RenderFrame<br/>最终绘制数据"]
    Renderer["Renderer<br/>纯绘制"]

    View --> Session
    Session --> Document
    Session --> Cursor
    Session --> Decorations
    Session --> Layout
    Document --> Layout
    Layout --> Snapshot
    Snapshot --> Compose
    Cursor --> Compose
    Decorations --> Compose
    Compose --> Frame
    Frame --> View
    View --> Renderer
```

依赖方向固定为：

```text
语义状态 -> 布局准备 -> 帧组合 -> 绘制
```

Layout 不修改 Cursor，Renderer 不读取 Document，DecorationStore 不计算像素矩形。
模块之间不互相调度，EditorSession 是唯一协调者。

## 2. EditorViewItem

- 是 Qt Quick 与编辑器核心之间的适配器。
- 转发键盘、鼠标、滚轮和输入法事件。
- 在 GUI 线程调用 `EditorSession::buildRenderFrame()`，合并同一事件循环内的重复刷新请求。
- 通过互斥保护发布不可变 RenderFrame；`paint()` 只读取已发布帧并调用 Renderer。
- RenderFrame 不携带 QTextLayout；非 ASCII 正文和输入法预编辑在 GUI
  线程转换为 QGlyphRun 后再发布。
- 使用 `QQuickPaintedItem::Image`，不直接持有或切换 OpenGL Context。
- 不读取 Document 生成文本行，不进行坐标换算，不创建 QTextLayout。

## 3. EditorSession

- 持有单窗口的 Document、Cursor、Layout、Undo 和搜索状态。
- 接收最终交互命令并在内部检查 enabled 与固定操作限制。
- 调用 Layout 准备当前视口的 Snapshot。
- 请求 Parser 和 Search 生成可见范围的语义装饰。
- 将 Snapshot、Cursor 状态、装饰和配置交给 `composeRenderFrame()`。
- 通过 `buildRenderFrame()` 将最终 RenderFrame 返回给 EditorViewItem。

EditorSession 不再逐行计算文本坐标，也不存在 `buildRenderContext()`。

## 4. EditorViewLayout

EditorViewLayout 是 Session 独占的唯一布局对象，绑定只读
`TextDocumentReader`，负责：

- 字体度量、固定行高、gutter、viewport 和滚动位置。
- 可见行范围、内容宽高和滚动条比例。
- 文档 offset、行列、视图坐标之间的转换。
- 可见行文本准备和非 ASCII QTextLayout 创建。
- 光标、选区、搜索和输入法预编辑所需的几何基础。
- 有界的可见行布局缓存。

它不负责：

- 绘制。
- 修改 Document 或 Cursor。
- 决定搜索、语法和诊断语义。
- 选择主题颜色。

### TextLayoutOptions

布局配置集中在 `TextLayoutOptions`：

- font。
- minimumLineHeight 和 verticalPadding。
- horizontalTrailingSpace 和水平余量列数。
- 最大缓存行数与缓存 QChar 数。
- 单行完整塑形阈值。

默认值保持 Consolas 10pt、固定行高和无自动换行。

## 5. PreparedLine 与布局缓存

`PreparedLine` 是一行当前帧可以直接使用的布局结果，包含：

- 行号、行首 offset、行长度和换行标记。
- 可见列范围与可见文本切片。
- 行号矩形、正文位置和完整布局原点。
- ASCII 快速路径标志。
- 复用的 `QTextLayout`。

缓存同时受两项限制：

```text
maximumCachedLineCount = 256
maximumCachedQChars = 2 * 1024 * 1024
```

失效规则：

- 普通行内编辑只删除受影响行，后续缓存行只调整行首 offset。
- 插入或删除换行时删除 `firstAffectedLine` 之后的缓存。
- 初始化和重新绑定文档时清空缓存。
- 垂直滚动复用仍位于缓存中的 PreparedLine。
- 输入法预编辑变化不清空正文行缓存。

超长行只读取当前水平窗口附近的文本切片。ASCII 超长行继续使用 O(1)
固定宽度映射；可见切片包含非 ASCII 字符时由 QTextLayout 塑形，不在
Renderer 中退化为逐字符绘制。

## 6. EditorLayoutSnapshot

`EditorLayoutSnapshot` 是一帧的脱离业务对象的布局值：

- document revision 和长度。
- viewport、scroll、font、行高和 gutter。
- 可见行与可见 offset 范围。
- PreparedLine 列表。
- 输入法预编辑文本的布局结果。

Snapshot 不保存 `DocumentModel*`、`EditorCursor*` 或搜索对象指针。
它提供统一映射：

```cpp
QRectF cursorRect(int offset) const;
QRectF preeditCursorRect(int offset) const;
QVector<QRectF> rectsForRange(const SelectionRange& range) const;
int offsetAtViewPoint(const QPointF& point) const;
```

绘制、鼠标命中、选区和输入法光标使用同一份布局数据。

## 7. RenderFrame 组合

`composeRenderFrame()` 是无状态函数：

```cpp
RenderFrame composeRenderFrame(
    const EditorLayoutSnapshot& layout,
    const EditorViewState& state,
    const EditorViewConfig& config,
    const QRectF& exposedRect,
    qreal devicePixelRatio);
```

它负责：

- 将 Cursor 选区转换为最终矩形。
- 将 Search 装饰转换为搜索背景矩形。
- 将 Syntax 装饰转换为每行颜色区间。
- 生成当前行、光标和输入法预编辑的最终绘制数据。
- 根据 RenderTheme 解析装饰颜色。

它不读取 Document、不执行搜索、不修改 Store，也不创建长期对象。

## 8. Renderer

Renderer 的公开接口只有：

```cpp
void paint(QPainter& painter, const RenderFrame& frame) const;
```

绘制阶段固定为：

```text
paintBackground
paintUnderlays
paintGutter
paintTextLines
paintOverlays
paintCaret
```

Renderer 不创建也不读取 QTextLayout。ASCII 行按颜色区间批量 `drawText`；
非 ASCII 行和输入法文本使用 RenderFrame 中的只读 QGlyphRun。
QTextLayout 只存在于 GUI 线程的 EditorViewLayout 缓存和帧组合阶段。

Renderer 不认识 SearchState、EditorCursor、DocumentModel 或
TextDecorationStore。它只理解 RenderFrame 中的最终视觉数据。

## 9. 渲染调用链

```text
GUI 线程：
EditorSession::repaintRequested()
  -> EditorViewItem::scheduleFrameRefresh()
  -> EditorViewItem::refreshFrame()
  -> EditorSession::buildRenderFrame()
  -> EditorViewLayout::prepareLayout()
  -> EditorLayoutSnapshot
  -> EditorSession::prepareVisibleHighlights(snapshot)
  -> TextDecorationStore::decorationsInRange()
  -> composeRenderFrame()
  -> EditorViewItem::publishFrame()

Qt Quick 渲染线程：
EditorViewItem::paint()
  -> 复制已发布 RenderFrame 的共享只读句柄
  -> Renderer::paint()
  -> paintBackground / Underlays / Gutter / Text / Overlays / Caret
```

一帧只物化可见行文本，内存和文档总大小无关。
渲染线程不访问 EditorSession、Document、Cursor、Layout 或 DecorationStore。

## 10. 鼠标与输入法调用链

鼠标命中：

```text
EditorViewItem::mousePressEvent()
  -> EditorSession::setCursorFromPoint()
  -> EditorSession::positionAt()
  -> EditorViewLayout::prepareLayout()
  -> EditorLayoutSnapshot::offsetAtViewPoint()
  -> EditorCursor::setPosition()
```

输入法预编辑：

```text
EditorViewItem::inputMethodEvent()
  -> EditorSession::setPreeditText()
  -> repaintRequested()
  -> EditorViewLayout::prepareLayout(preedit)
  -> PreparedInlineText / QTextLayout
  -> composeRenderFrame()
  -> Renderer::paintOverlays()
```

输入法提交仍创建 EditCommand 并进入统一编辑与 Undo 链路。
Rope 只保存提交后的 Unicode QChar，不记录输入法或源编码类型。

## 11. 搜索结果与缓存窗口

SearchEngine 是无状态工具，只接收 Rope 快照、查询参数和取消标记并返回值结果。
初次搜索扫描指定范围，得到精确总匹配数，同时最多保存 1000 个匹配：

```text
totalMatchCount    文档中精确匹配总数
cacheFirstOrdinal  当前缓存首项的全局零基序号
matches            最多 1000 项的连续缓存窗口
selectedOrdinal    当前匹配的全局零基序号
selectedMatch      当前匹配的 offset 与 length
```

SearchState 只保存上述查询状态，不执行搜索、导航或替换。窗口内“上一个/下一个”
直接移动缓存索引；越过缓存边界时，EditorSession 生产一个前向或后向窗口任务，
SearchEngine 返回相邻窗口，EditorSession 根据任务方向与是否回绕计算
`cacheFirstOrdinal`。因此第 1000 项之后仍可继续导航，状态栏始终显示精确的
`当前项/总数`，不再用 `?` 或 `+` 表示未知数量。

全部替换只允许在匹配总数不超过 1000 且缓存包含完整结果时执行；超过上限仍可
逐项替换。搜索缓存只影响驻留内存，不改变可导航范围。

## 12. 装饰扩展边界

`TextDecorationStore` 继续统一保存：

```cpp
offset + length + DecorationKind
```

SearchEngine、ParserService 和未来 NC 诊断只产生语义装饰。新增 NC
语法颜色或错误提示时，只扩展 DecorationKind、主题映射和对应绘制阶段，
不修改 Document、Cursor 或 Rope。

当前 `ParserService` 及 Syntax 装饰结构保留，但 Session 中的可见文本解析和
Syntax 装饰读取已暂时注释关闭。活动高亮链路目前只生成并读取 Search 装饰。

## 13. Workspace 文件动作

左侧文件动作采用两种明确语义：

- `createNewDocument()`：没有窗口时追加空 Session；已有活动窗口时用新的空
  Session 替换该模型行。
- `openFile(path)`：没有窗口时追加加载结果；已有活动窗口时用加载成功后的
  Session 替换该模型行。
- `openAdditionalFile(path)`：始终追加加载结果，窗口总数不得超过四个。

替换不是对旧 `EditorSession::initialize()` 的重复调用。Workspace 先完整创建并
初始化新 Session，成功后才在同一模型行交换对象，从而清空旧文档的 Cursor、
Undo、Search 和布局状态；加载或初始化失败时旧 Session 保持不变。

脏文档的新建、打开和关闭共用一个 `PendingSessionAction`。QML 只展示统一的
保存、放弃和取消对话框：

- 保存成功且保存结果仍对应当前内容时，Workspace 继续延迟动作。
- 放弃直接继续延迟动作。
- 取消清除延迟动作，不改变 Session。
- 需要另存为时，文件路径仍由 QML 对话框提供，动作状态保留在 Workspace。

## 14. 运行时故障处理

生产源码不使用 `Q_ASSERT` 或 `Q_ASSERT_X` 维护运行时不变量。Debug 和 Release
构建采用相同的可恢复行为：

- `EditorViewItem` 收到来自非所属线程的刷新请求时，通过 queued invocation
  排队回 GUI 线程，不直接访问 QQuickItem 状态。
- `EditorSession::buildRenderFrame()` 被错误线程调用时，不读取 Document、
  Layout 或 Cursor；返回可安全绘制的空白帧，并在 Session 线程发送一次
  `errorOccurred()`。
- Workspace 在提交加载或保存前先登记 `PendingFileOperation` 并持有
  `HeavyTaskToken`。检测到文件任务冲突时拒绝新请求并保留原任务状态。
- 错误通过状态栏非阻塞显示。错误路径不得终止进程、覆盖已有任务状态或留下
  未受跟踪的后台操作。

架构测试递归扫描 `src/`，防止重新引入终止式 Qt 断言。

## 15. 当前约束

- C++14 与 Qt 5.15.1。
- 文档位置使用 UTF-16 QChar offset。
- 固定行高、等宽字体、无自动换行。
- 不实现 Emoji 字素簇和双向文本编辑语义。
- 单窗口多光标和同文档多窗口共享不在当前范围。
- PersistentRope 不保存字体、像素宽度、QTextLayout 或视口缓存。
