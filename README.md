# BigNCFileEditor

使用 Qt 5.15.1、QML 和 C++14 实现的大文件 NC 文本编辑器。

当前架构以
[editor_architecture_call_relationships_v22.md](editor_architecture_call_relationships_v22.md)
为基准，V21 及更早版本作为历史设计记录保留。

## 架构

- `EditorWorkspace` 管理最多四个 Session、活动窗口、内部剪贴板和文件动作。
- `WorkspaceTaskManager` 统一执行加载、保存和搜索，当前最多运行一个耗时任务。
- QML `EditorLineView` 与 `EditorSession` 一一对应，使用原生 `ListView`
  显示两屏左右的行窗口，并由唯一活动 `TextEdit` 接收输入法和键盘输入。
- `EditorSession` 统一接收明确的编辑和导航命令并协调 Cursor、文档和行窗口，不保存选择模式或计算像素几何。
- `CurrentFindSession` 绑定抽象 `FindTarget`，独立管理当前查询、匹配窗口、导航和搜索任务。
- `DocumentModel` 是文档聚合根，持有 `PersistentRope` 和 `UndoManager`。
- `EditCommand` 只描述文本变化，真正修改由 `DocumentModel` 完成。
- `DocumentIO` 和 `SearchEngine` 是同步、无状态的工作算法。
- `EditorLineWindowModel` 管理纵向虚拟窗口，并投影视口附近的行、选区和搜索装饰。
- QML `TextEdit` 是字符宽度、光标矩形和水平滚动范围的唯一几何来源。
- `EditorErrorCode` 表示业务错误，`EditorErrorUtil` 统一提供界面提示。

## 固定限制

- 原始文件最大 100 MiB。
- 解码后文档最大 48 Mi QChars。
- 单行最大 16,384 QChars，超限文件或编辑会被原子拒绝。
- 文档最大 5,000,000 行，Rope 最大 100,000 个节点。
- 单次交互操作最大 524,288 QChars。
- Workspace 内部剪贴板最大 524,288 QChars。
- Undo/Redo 总计最多保留 50 条 Command。
- 同时最多打开四个编辑窗口。

编辑器不访问系统剪贴板。文档操作快捷键和 Shift 扩展选区保持禁用；
选区只能在固定编辑菜单开启选择模式后通过鼠标拖动形成。

## 已实现

- UTF-8、UTF-8 BOM、UTF-16 LE/BE 和 GB18030 探测。
- 分块加载、分块保存以及 LF/CRLF 归一化和恢复。
- 光标移动、鼠标多选、选区直接输入替换、内部复制粘贴和原生 Qt 输入法。
- 插入、删除、批量替换、撤销和恢复。
- 大文件有界行窗口、虚拟滚动和长行水平滚动。
- 异步搜索、精确匹配计数、有界结果窗口和跨窗口导航。
- 可滚动侧边栏、每窗口固定编辑菜单和唯一查找替换对话框。
- 新建/打开替换当前窗口，打开更多追加窗口。
- 脏文档替换或关闭前的保存、放弃和取消流程。

`ParserService` 和 Syntax 装饰结构仍保留，但当前不接入活动显示链路。
NC 解析、多光标和同一文档多窗口共享尚未实现。

## 构建

```powershell
C:\Qt\5.15.1\mingw81_64\bin\qmake.exe BigNCFileEditor.pro
C:\Qt\Tools\mingw810_64\bin\mingw32-make.exe -j4
```

测试工程位于 `tests/tests.pro`。也可使用 CMake 同时构建应用和
`editor_core_tests`，并通过 `ctest` 运行测试。
