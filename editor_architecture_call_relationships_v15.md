# BigNCFileEditor 架构与调用关系 V15

V15 是当前实现的基准文档。V14 及更早版本保留为设计演进记录。
本版在 V14 的编辑与撤销模型之上，收敛文本装饰、搜索、字体布局和渲染职责。

## 1. 总体结构

```mermaid
flowchart TD
    QML["QML / EditorViewItem"] --> Workspace["EditorWorkspace"]
    QML --> Session["EditorSession"]
    Workspace --> Session
    Workspace --> IO["DocumentIO"]
    Workspace --> Clipboard["EditorClipboard"]
    Workspace --> Gate["WorkspaceTaskGate"]
    Workspace --> Async["AsyncTaskService"]

    Session --> Cursor["EditorCursor"]
    Session --> Layout["EditorViewLayout"]
    Session --> Renderer["Renderer"]
    Session --> History["UndoManager"]
    Session --> Document["DocumentModel"]
    Session --> SearchState["SearchState"]
    Session --> Decorations["TextDecorationStore"]
    Session --> Parser["ParserService"]

    History --> Command["EditCommand"]
    History --> Document
    Document --> Rope["PersistentRope"]
    Rope --> Snapshot["O(1) Rope Snapshot"]
    Snapshot --> Search["SearchEngine"]
    Snapshot --> IO
    Parser --> Decorations
    Search --> Decorations
    Decorations --> Context["RenderContext"]
    Layout --> Context
    Context --> Renderer
```

核心依赖方向是“界面与调度层 -> 文档服务层 -> Rope 存储层”。
`PersistentRope` 不包含字体、显示宽度、Qt 信号、线程或 Session 状态。
`Renderer` 只接收 `RenderContext`，不读取业务对象。

## 2. 主要职责

### EditorWorkspace

- 管理最多四个 `EditorSession` 和唯一活动 Session。
- 持有内部剪贴板、文件 IO、单线程异步服务和耗时任务门禁。
- 打开、保存、另存为和关闭文件。
- 耗时任务期间统一禁用 Session 和侧边功能栏。

### EditorSession

- 是单个编辑窗口的交互调度者。
- 持有 Document、Cursor、Layout、Renderer、Undo、SearchState 和装饰存储。
- 接收输入、菜单、输入法、搜索和替换等最终命令。
- 在内部检查 enabled、字符上限和操作前置条件。
- 创建 `EditCommand`，但不直接修改 Rope。
- 组装当前帧 `RenderContext`，并请求 Renderer 绘制。

### DocumentModel

- 是正文的唯一所有者和唯一提交者。
- 持有 `PersistentRope`、revision、content state 和文件元数据。
- 对外实现只读 `TextDocumentReader`。
- 私有 `applyCommand()` 在候选 Rope 上完成验证和原子提交。
- 提供 O(1) Rope 快照给搜索和保存。

### PersistentRope

- 保存 UTF-16 `QChar` 正文。
- 节点只缓存子树字符数、换行数和节点数。
- 支持分块构造、区间读取、行定位、持久化替换和 O(1) 快照。
- 不判断字符编码类型，不缓存显示列，不参与字体布局。

### EditorCursor

- 保存 position、anchor 和 preferredColumn。
- 所有光标移动与选区状态变化都通过 Cursor 完成。
- 行列是从 `TextDocumentReader` 派生的只读状态。
- Cursor 不执行正文修改；Session 读取其快照创建 Command。

### EditCommand 与 UndoManager

- `EditCommand` 是记录一组文本变化及编辑前后选区的值对象。
- 插入、删除、替换和全部替换使用同一种 Command 表示。
- `UndoManager` 是 `DocumentModel::applyCommand()` 的唯一调用者。
- Undo 与 Redo 总计最多保留 50 条 Command。
- 连续普通输入可以合并，但单条 Command 不得超过交互字符上限。

## 3. 统一文本装饰

```cpp
enum class DecorationSource {
    Syntax,
    Search,
    Diagnostics
};

struct TextDecoration {
    int offset;
    int length;
    DecorationKind kind;
};
```

`TextDecorationStore` 按来源保存带 revision 的半开区间 `[offset, offset + length)`：

- Syntax：当前可见文本的轻量词法着色。
- Search：普通匹配和当前匹配。
- Diagnostics：为以后语法诊断预留，当前不实现 NC 解析任务。

不同来源可以独立替换和失效，搜索不会覆盖语法颜色，未来诊断也无需修改
Renderer。Store 只保存装饰数据，不读取文档、不发起解析、不决定绘制颜色。

`ParserService` 是纯计算服务：

```cpp
QVector<TextDecoration> parseVisibleText(
    int documentOffset,
    const QString& text) const;
```

它返回脱离 Parser 生命周期的结果，不持有 Document、Store 或 Renderer。

## 4. 搜索模型

### SearchEngine

`SearchEngine` 是无状态工具类，只接收快照和查询参数：

- `findAll()`：收集最多 1000 个结果，并报告是否截断。
- `findOne()`：从锚点向前或向后查找一个结果，可回绕。
- `findInRange()`：为可见区域生成局部匹配。
- `matchesAt()`：替换前验证当前匹配仍然有效。

它遍历 Rope Snapshot 的共享 Chunk，不构造完整文档字符串，不移动光标，
不修改文档，也不更新界面状态。

### SearchState

`SearchState` 只保存当前查询的状态：

- query、revision 和 requestId。
- 最多 1000 个缓存匹配。
- 当前匹配和其缓存索引。
- searching、queryTooLong 和 truncated。

完整结果可以在缓存中直接前后导航。结果被截断后，离开缓存范围的导航由
`SearchEngine::findOne()` 完成，当前索引为 `-1`，不会伪装成缓存第一个结果。
全部替换只允许使用当前 revision 的完整结果；外部仍直接调用 `replaceAll()`，
不查询 canReplaceAll，Session 在内部拒绝截断结果。

### 搜索调用链

```text
FindReplaceDialog
  -> EditorSession::findText(query)
  -> EditorSession::startSearch()
  -> EditorSession::launchSearch()
  -> DocumentModel::createSearchSnapshot()
  -> AsyncTaskService::submit()
  -> SearchEngine::findAll()
  -> EditorSession::handleSearchResult()
  -> SearchState::applyResult()
  -> EditorCursor::selectRange()（需要选中当前匹配时）
  -> EditorSession::invalidateVisibleSearchDecorations()
  -> searchChanged() / repaintRequested()
```

绘制前只在可见行及查询长度边界内调用 `findInRange()`，结果写入 Search 来源。
因此搜索高亮数量由视口大小限制，不依赖整个文档的匹配总数。

## 5. 字体布局

文档位置、Cursor、Command 和搜索结果统一使用 UTF-16 `QChar` 偏移。
编码与字符位置属于 Document；像素宽度属于 `EditorViewLayout`。

`EditorViewLayout` 负责：

- 字体、行高、视口和滚动位置。
- 可见行列、光标矩形、选区矩形和坐标命中。
- 文本偏移到像素位置的转换。
- 输入法预编辑文字及预编辑光标的 advance。

普通长度的非 ASCII 行使用 `QTextLayout`，由 Qt 完成字体回退和字形 advance。
纯 ASCII 行使用固定等宽字符快路径。超过 65,536 QChar 的超长行也使用
固定宽度近似，避免为了一个可见窗口扫描或塑形整条长行。

本阶段不实现 Emoji 字素簇、双向文本和任意比例字体编辑语义。

## 6. 纯渲染

`EditorSession::buildRenderContext()` 只放入当前帧可直接绘制的数据：

- 可见行文本、行号、位置和颜色区间。
- 当前行、搜索、选区和光标矩形。
- 输入法预编辑文本和矩形。
- 字体、裁剪区域和主题颜色。

`Renderer::paint(QPainter&, const RenderContext&)`：

- 不包含 Document、Cursor、Search、Decoration 或 Layout 头文件。
- 不查询文档，不修改 Store，不调度任务。
- 纯 ASCII 行走一次 `drawText` 的快路径。
- 非 ASCII 行和预编辑文字使用 `QTextLayout`。

## 7. 普通编辑调用链

```text
EditorViewItem::keyPressEvent()
  -> EditorSession::insertText()
  -> EditorCursor::snapshot()
  -> EditorLimits::interactiveOperationFits()
  -> EditCommand::replace(DocumentModel const&, ...)
  -> EditorSession::applyCommand()
  -> UndoManager::execute(EditCommand, DocumentModel&)
  -> DocumentModel::applyCommand(Redo)
  -> PersistentRope::replaced()
  -> DocumentModel::validateCandidate()
  -> 原子提交 Rope、revision 和 content state
  -> UndoManager::push()
  -> EditorSession::finishEdit()
  -> EditorCursor::notifyDocumentChanged()
  -> EditorCursor::setSelection()
  -> TextDecorationStore 清理失效来源
  -> SearchState 失效并延迟刷新
  -> EditorViewLayout::updateVisibleRange()
  -> repaintRequested()
```

输入法提交、删除、粘贴、替换当前匹配和全部替换都复用这一链路。

## 8. 输入法调用链

```text
EditorViewItem::inputMethodEvent()
  -> EditorSession::setPreeditText()
  -> EditorViewLayout::textAdvance()
  -> repaintRequested()
  -> Renderer 使用 QTextLayout 绘制预编辑文字

输入法提交
  -> EditorSession::commitInputMethodText()
  -> EditCommand::replace()
  -> 通用编辑链路
```

Rope 只保存提交后的 Unicode `QChar`，无需记录“该字符来自哪种编码或输入法”。

## 9. 文件任务与固定限制

文件加载和保存仍由 `WorkspaceTaskGate` 串行化，`AsyncTaskService` 的耗时线程池
最大线程数为 1。取消只设置取消标记，Token 在线程完成回调后才释放。

| 限制 | 数值 |
| --- | ---: |
| 原始文件 | 100 MiB |
| 解码后文档 | 48 Mi QChars |
| 文档行数 | 5,000,000 |
| Rope 节点数 | 100,000 |
| 单次交互删除量加插入量 | 524,288 QChars |
| 内部剪贴板 | 524,288 QChars |
| Undo/Redo 总历史 | 50 Commands |
| 搜索查询 | 65,536 QChars |
| 缓存搜索结果 | 1,000 Matches |
| 完整字体塑形行 | 65,536 QChars |

## 10. 当前边界

- 编码支持保持 UTF-8、UTF-8 BOM、UTF-16 LE/BE BOM 和 GB18030 回退。
- NC 完整解析与语法诊断仍是后期任务，本版只准备统一装饰入口。
- 单窗口多光标和同文档多窗口共享不在当前范围。
- 继续使用 C++14，避免引入仅新版本编译器支持的语法。
