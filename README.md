# BigNCFileEditor

使用 Qt 5.15、QML 和 C++ 实现的大文件 NC 文本编辑器。当前架构以 [editor_architecture_call_relationships_v12.md](editor_architecture_call_relationships_v12.md) 为准，更早版本作为历史设计保留。

## 架构

- `EditorWorkspace` 管理最多四个 `EditorSession`、唯一活动窗口以及全局耗时任务资源。
- `EditorViewItem` 与 `EditorSession` 一一对应，只负责 Qt 输入事件适配和绘制入口。
- `EditorSession` 独占持有 `DocumentModel`，但不能直接修改正文；所有正文修改必须经过 `UndoManager -> EditCommand -> DocumentModel`。
- `DocumentModel` 直接持有不可变 `PersistentRope`，统一维护正文、行信息、revision、dirty 状态和单文档容量约束。
- `SearchEngine` 是无状态纯算法；Session直接向`AsyncTaskService`提交搜索任务并处理返回结果。
- 搜索和保存通过 O(1) Rope 根快照读取固定 revision，不复制完整正文。
- `WorkspaceTaskGate` 与单线程 `AsyncTaskService` 保证加载、保存和搜索不会并行执行。

## 资源约束

- 每个文档的受管存储估算不得超过100 MiB，不再维护所有文档的共享总额度。
- 受管存储包括活动 Rope 叶子、节点和 DocumentModel 基础元数据。
- ASCII 或 UTF-8 NC 文件解码为 UTF-16 后通常占原始字节数约两倍，因此常见工作范围约为 40 到 50 MiB。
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
- 持久化 Rope、O(1) 快照以及树内行号/列号查询

NC语义解析、诊断、多光标和同一文档多窗口共享尚未实现。

## 构建

```powershell
C:\Qt\5.15.1\mingw81_64\bin\qmake.exe BigNCFileEditor.pro
C:\Qt\Tools\mingw810_64\bin\mingw32-make.exe -j4
```

测试工程位于 `tests/tests.pro`，覆盖 Rope 随机差异、加载、编辑、撤销、渲染、搜索、容量限制和保存。
