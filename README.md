# BigNCFileEditor

使用 Qt 5.15、QML 和 C++ 实现的大文件 NC 文本编辑器。当前架构以 [editor_architecture_call_relationships_v11.md](editor_architecture_call_relationships_v11.md) 为准，更早版本作为历史设计保留。

## 架构

- `EditorWorkspace` 管理最多四个 `EditorSession`、唯一活动窗口以及全局耗时任务资源。
- `EditorViewItem` 与 `EditorSession` 一一对应，只负责 Qt 输入事件适配和绘制入口。
- `EditorSession` 独占持有 `DocumentModel`，但不能直接修改正文；所有正文修改必须经过 `UndoManager -> EditCommand -> DocumentModel`。
- `DocumentModel` 直接持有 `PieceTable` 和 `LineIndex`，统一维护正文、行索引、revision、dirty状态和单文档容量约束。
- `SearchEngine` 是无状态纯算法；Session直接向`AsyncTaskService`提交搜索任务并处理返回结果。
- `PieceTable`选择局部压缩候选，Session负责异步调度，DocumentModel校验revision和storage generation后提交。
- `WorkspaceTaskGate`与单线程`AsyncTaskService`保证加载、保存、搜索和压缩不会并行执行。

## 资源约束

- 每个文档的受管存储估算不得超过100 MiB，不再维护所有文档的共享总额度。
- 受管存储包括PieceTable文本缓冲区、Piece节点、LineIndex和DocumentModel基础元数据。
- ASCII或UTF-8 NC文件通常可打开约40到50 MiB，换行密集文件会因LineIndex占用更早达到上限。
- Undo/Redo独立限制为最多50条Command；单次交互操作不得超过1 MiB。
- 原始文件预检查上限为100 MiB，文档最大行数为5,000,000行。
- 文档操作快捷键和Shift扩展选区保持禁用，选区由长按菜单开启多选后拖动形成。

## 已实现

- UTF-8、UTF-16 LE/BE、GB18030检测以及分块加载和保存
- LF/CRLF归一化和原格式保存
- 光标移动、鼠标多选、剪贴板和输入法预编辑
- 插入、删除、批量替换、撤销和恢复
- 大文件可见区域渲染、虚拟滚动和长行水平滚动
- 异步查找、结果分页、当前匹配选择、替换和全部替换
- 可滚动侧边栏、长按浮动菜单和唯一查找替换对话框
- PieceTable碎片检测、局部增量压缩及过期结果校验

NC语义解析、诊断、多光标和同一文档多窗口共享尚未实现。

## 构建

```powershell
C:\Qt\5.15.1\mingw81_64\bin\qmake.exe BigNCFileEditor.pro
C:\Qt\Tools\mingw810_64\bin\mingw32-make.exe -j4
```

测试工程位于`tests/tests.pro`，覆盖加载、编辑、渲染、搜索、容量限制、局部压缩和保存。
