# BigNCFileEditor

使用 Qt 5.15.1、QML 和 C++14 实现的大文件 NC 文本编辑器。
当前架构以
[editor_architecture_call_relationships_v17.md](editor_architecture_call_relationships_v17.md)
为基准，更早版本作为历史设计记录保留。

## 架构

- `EditorWorkspace` 管理最多四个 `EditorSession`、唯一活动窗口、内部剪贴板和文件任务。
- `EditorViewItem` 与 `EditorSession` 一一对应，只适配 Qt 输入事件和绘制入口。
- `EditorSession` 调度 Cursor、布局、渲染、搜索和编辑，不直接修改正文。
- `EditCommand` 是只记录文本变化的值对象。
- `UndoManager` 管理最多 50 条 Undo/Redo 历史。
- `DocumentModel` 是唯一正文修改者，直接持有不可变 `PersistentRope`。
- `SearchEngine` 是无状态算法，搜索和保存读取 O(1) Rope 快照。
- `TextDecorationStore` 统一保存语法、搜索和未来诊断的文本装饰。
- `EditorViewLayout` 使用 Qt 字体布局处理非 ASCII 文本，Rope 不保存显示宽度。
- `EditorViewLayout` 生成可复用的 `EditorLayoutSnapshot`，绘制、命中测试和输入法共享同一份布局结果。
- `Renderer` 只消费当前帧 `RenderFrame` 中的文本或 `QGlyphRun`，不访问 `QTextLayout`。
- `WorkspaceTaskGate` 与单线程 `AsyncTaskService` 保证耗时任务串行执行。
- 生产源码不使用 `Q_ASSERT`；线程和任务状态异常采用排队、拒绝、空白帧及非阻塞错误提示。

## 固定限制

- 原始文件最大 100 MiB。
- 解码后文档最大 48 Mi QChars。
- 文档最大 5,000,000 行、Rope 最大 100,000 个节点。
- 单次交互删除量加插入量最大 524,288 QChars。
- Workspace 内部剪贴板最大 524,288 QChars。
- Undo/Redo 总计最多 50 条 Command。

编辑器不访问系统剪贴板。文档操作快捷键和 Shift 扩展选区保持禁用，
选区由长按菜单开启多选后拖动形成。

## 已实现

- UTF-8、UTF-8 BOM、UTF-16 LE/BE 和 GB18030 探测。
- 分块加载、分块保存、LF/CRLF 归一化与原格式保存。
- 光标移动、鼠标多选、内部复制粘贴和输入法预编辑。
- 基于 `QTextLayout` 的中文正文、光标、选区和输入法显示。
- 插入、删除、批量替换、撤销和恢复。
- 大文件可见区域渲染、虚拟滚动和长行水平滚动。
- 异步搜索、精确匹配计数、有界结果窗口、跨窗口方向导航、替换和全部替换。
- 可滚动侧边栏、长按浮动菜单和唯一查找替换对话框。

NC 语义解析、诊断、多光标和同一文档多窗口共享尚未实现。

## 构建

```powershell
C:\Qt\5.15.1\mingw81_64\bin\qmake.exe BigNCFileEditor.pro
C:\Qt\Tools\mingw810_64\bin\mingw32-make.exe -j4
```

测试工程位于 `tests/tests.pro`，覆盖 Rope 随机差异、编辑、撤销、渲染、
搜索、文件 IO、固定限制和架构依赖。

也可以使用 CMake 同时构建应用和 `editor_core_tests`，并通过 `ctest` 运行测试。
