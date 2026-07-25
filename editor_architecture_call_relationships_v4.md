# Qt5 + QML + C++ 大文件编辑器架构说明 v4

> 本文件保留为历史版本。当前实现与职责说明请参阅 `editor_architecture_call_relationships_v5.md`。

> 本文档用于指导 Codex 按统一架构重构编辑器代码。  
> 当前技术栈：Qt 5.15、前端 QML、后端 C++。  
> 当前业务约束：最多 4 个编辑窗口；每个窗口暂时只能打开 1 个文件；暂时不允许打开重名文件；编辑核心面向大文件场景。

---

## 1. 架构总原则

本项目采用：

```text
QML 负责界面外壳
C++ 负责编辑器内核
```

QML 只负责：

```text
主窗口布局
工具栏
状态栏
四窗口排布
打开/保存按钮
滚动条外观
错误提示
加载提示
```

C++ 负责：

```text
文件 IO
异步任务
多窗口 session 管理
文本缓冲区
光标/选区
滚动状态
编辑命令
撤销重做
布局计算
文本渲染
语法高亮
搜索
```

禁止使用 QML `TextArea` 作为大文件编辑器核心。  
`TextArea` 只能作为普通小型输入框使用，不作为主编辑区。

主编辑区应使用 C++ 自定义 QML Item，例如：

```cpp
class EditorViewItem : public QQuickPaintedItem
```

---

## 2. 最终总体关系图

```text
QML MainWindow
    │
    ├── ToolBar / Menu / StatusBar
    │
    └── EditorWorkspaceView
            │
            └── model: EditorWorkspace


C++:

EditorWorkspace : QAbstractListModel
    │
    ├── owns DocumentIO
    ├── owns AsyncTaskService
    ├── owns EditorSession[0]
    ├── owns EditorSession[1]
    ├── owns EditorSession[2]
    └── owns EditorSession[3]


EditorSession
    ├── owns DocumentModel
    │       └── owns TextBuffer
    │               ├── PieceTable / PieceTree
    │               └── LineIndex
    │
    ├── owns EditorState
    │       ├── Cursor / CursorSet
    │       ├── SelectionRange / SelectionSet
    │       ├── preferredColumn
    │       └── overwriteMode
    │
    ├── owns ViewState
    │       ├── scrollX
    │       ├── scrollY
    │       ├── viewportSize
    │       ├── firstVisibleLine
    │       └── lastVisibleLine
    │
    ├── owns EditorController
    ├── owns InputController
    ├── owns LayoutEngine
    ├── owns Renderer
    ├── owns ParserService
    ├── owns SearchService
    ├── owns HighlightStore
    ├── owns SearchResultStore
    └── owns UndoManager


QML Delegate / EditorPane
    └── owns EditorViewItem
            └── references EditorSession
```

核心关系：

```text
EditorWorkspace owns EditorSession
EditorSession owns Renderer
QML owns EditorViewItem
EditorViewItem references EditorSession
EditorViewItem calls session->renderer()->paint(...)
```

---

## 3. 删除的层

为避免过度设计，当前版本取消以下对象：

```text
EditorWorkspaceBackend
EditorSessionModel
```

不再使用：

```text
QML → EditorWorkspaceBackend → EditorWorkspace → EditorSessionModel → EditorSession
```

改为：

```text
QML → EditorWorkspace : QAbstractListModel → EditorSession
```

原因：

```text
最多只有 4 个窗口
窗口结构固定
每个窗口暂时只打开一个文件
不需要额外 model 包装层
不需要额外 backend 门面层
```

---

## 4. EditorWorkspace 职责

`EditorWorkspace` 直接继承 `QAbstractListModel`。

它同时承担两个职责：

```text
1. 作为 QML model 暴露 EditorSession 列表
2. 管理最多 4 个 EditorSession 的生命周期
```

### 4.1 EditorWorkspace 负责

```text
管理 session 列表
检查最多 4 个窗口
检查是否打开重名文件
打开文件
关闭 session
保存指定 session
保存 active session
维护 activeIndex
向 QML 暴露 session / fileName / dirty / active 等 role
持有 DocumentIO
持有 AsyncTaskService
```

### 4.2 EditorWorkspace 不负责

```text
不负责文本插入
不负责字符删除
不负责光标移动
不负责选区变化
不负责撤销重做细节
不负责绘制文本
不负责语法解析细节
不负责搜索细节
不直接读写 QFile
不直接创建后台线程执行业务逻辑
```

### 4.3 推荐类结构

```cpp
class EditorWorkspace : public QAbstractListModel {
    Q_OBJECT

    Q_PROPERTY(int sessionCount READ sessionCount NOTIFY sessionCountChanged)
    Q_PROPERTY(int activeIndex READ activeIndex WRITE setActiveIndex NOTIFY activeIndexChanged)
    Q_PROPERTY(QObject* activeSession READ activeSessionObject NOTIFY activeIndexChanged)

public:
    enum Role {
        SessionRole = Qt::UserRole + 1,
        FileNameRole,
        FilePathRole,
        DirtyRole,
        ActiveRole
    };

    explicit EditorWorkspace(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int sessionCount() const;
    int activeIndex() const;
    void setActiveIndex(int index);

    QObject* activeSessionObject() const;

    Q_INVOKABLE void openFile(const QUrl& fileUrl);
    Q_INVOKABLE void closeSession(int index);
    Q_INVOKABLE void saveSession(int index);
    Q_INVOKABLE void saveActiveSession();
    Q_INVOKABLE QObject* sessionAt(int index) const;

signals:
    void sessionCountChanged();
    void activeIndexChanged();
    void errorOccurred(const QString& message);

private:
    bool canOpenFile(const QString& filePath) const;
    bool hasSameDisplayNameOpened(const QString& filePath) const;
    int indexOfSession(EditorSession* session) const;

private:
    static constexpr int MaxSessionCount = 4;

    QVector<std::unique_ptr<EditorSession>> m_sessions;
    int m_activeIndex = -1;

    AsyncTaskService m_asyncTaskService;
    DocumentIO m_documentIO;
};
```

---

## 5. EditorWorkspace 的 QAbstractListModel 规则

### 5.1 roleNames

```cpp
QHash<int, QByteArray> EditorWorkspace::roleNames() const {
    return {
        { SessionRole, "session" },
        { FileNameRole, "fileName" },
        { FilePathRole, "filePath" },
        { DirtyRole, "dirty" },
        { ActiveRole, "active" }
    };
}
```

### 5.2 data

```cpp
QVariant EditorWorkspace::data(const QModelIndex& index, int role) const {
    if (!index.isValid()) {
        return {};
    }

    int row = index.row();

    if (row < 0 || row >= m_sessions.size()) {
        return {};
    }

    EditorSession* session = m_sessions[row].get();

    switch (role) {
    case SessionRole:
        return QVariant::fromValue(static_cast<QObject*>(session));

    case FileNameRole:
        return session->fileName();

    case FilePathRole:
        return session->filePath();

    case DirtyRole:
        return session->isDirty();

    case ActiveRole:
        return row == m_activeIndex;

    default:
        return {};
    }
}
```

### 5.3 插入和删除 session 必须使用 model 通知

插入 session：

```cpp
beginInsertRows(QModelIndex(), row, row);
// push session
endInsertRows();
```

删除 session：

```cpp
beginRemoveRows(QModelIndex(), row, row);
// remove session
endRemoveRows();
```

禁止直接修改 `m_sessions` 而不调用 `beginInsertRows/endInsertRows` 或 `beginRemoveRows/endRemoveRows`。

---

## 6. EditorSession 职责

`EditorSession` 表示：

```text
一个编辑窗口 + 一个文件 + 这个窗口的完整编辑上下文
```

当前约束下：

```text
一个 EditorSession 拥有一个 DocumentModel
一个 EditorSession 对应一个 EditorViewItem
一个 EditorSession 对应一个文件
```

后续如支持同一文件多视图，可改为：

```text
多个 EditorSession 共享同一个 DocumentModel
但各自拥有 EditorState / ViewState
```

当前阶段不做共享 DocumentModel。

### 6.1 EditorSession 负责

```text
初始化一个窗口的全部编辑核心对象
持有 DocumentModel
持有 EditorState
持有 ViewState
持有 EditorController
持有 InputController
持有 LayoutEngine
持有 Renderer
持有 ParserService
持有 SearchService
持有 UndoManager
转发 repaintRequested / cursorChanged / selectionChanged 等信号
提供给 EditorViewItem 使用的访问接口
生成保存快照 TextSnapshot
```

### 6.2 EditorSession 不负责

```text
不管理多个窗口
不检查最多 4 个窗口
不检查重名文件
不直接使用 QFile 读写磁盘
不直接创建 QML Item
不依赖 EditorViewItem
```

### 6.3 推荐类结构

```cpp
class EditorSession : public QObject {
    Q_OBJECT

public:
    explicit EditorSession(QObject* parent = nullptr);

    void initialize(const LoadedDocument& loaded);

    QString fileName() const;
    QString filePath() const;
    bool isDirty() const;

    DocumentModel* document();
    EditorState* editorState();
    ViewState* viewState();

    EditorController* controller();
    InputController* inputController();
    LayoutEngine* layoutEngine();
    Renderer* renderer();

    HighlightStore* highlightStore();
    SearchResultStore* searchResultStore();

    TextSnapshot createSaveSnapshot() const;

signals:
    void repaintRequested();
    void cursorChanged();
    void selectionChanged();
    void scrollChanged();
    void dirtyChanged();

private:
    std::unique_ptr<DocumentModel> m_document;
    std::unique_ptr<EditorState> m_editorState;
    std::unique_ptr<ViewState> m_viewState;

    std::unique_ptr<UndoManager> m_undoManager;
    std::unique_ptr<LayoutEngine> m_layoutEngine;
    std::unique_ptr<Renderer> m_renderer;
    std::unique_ptr<ParserService> m_parserService;
    std::unique_ptr<SearchService> m_searchService;
    std::unique_ptr<HighlightStore> m_highlightStore;
    std::unique_ptr<SearchResultStore> m_searchResultStore;
    std::unique_ptr<EditorController> m_controller;
    std::unique_ptr<InputController> m_inputController;
};
```

---

## 7. EditorViewItem 与 EditorSession 的关系

`EditorViewItem` 是 QML 中的自定义可视控件。

它是：

```text
输入壳
绘制宿主
QML Item 适配层
```

它不是：

```text
文档模型
编辑控制器
完整渲染逻辑层
文件 IO 层
```

### 7.1 生命周期关系

```text
EditorWorkspace owns EditorSession
QML owns EditorViewItem
EditorViewItem references EditorSession
```

`EditorViewItem` 不拥有 `EditorSession`，只通过 `QPointer<EditorSession>` 弱引用当前绑定的 session。

```cpp
class EditorViewItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject* session READ session WRITE setSession NOTIFY sessionChanged)

public:
    QObject* session() const;
    void setSession(QObject* session);

    void paint(QPainter* painter) override;

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void inputMethodEvent(QInputMethodEvent* event) override;
    void geometryChange(const QRectF& newGeometry,
                        const QRectF& oldGeometry) override;

signals:
    void sessionChanged();
    void activated();

private:
    QPointer<EditorSession> m_session;
};
```

### 7.2 setSession 规则

```cpp
void EditorViewItem::setSession(QObject* sessionObject) {
    auto* session = qobject_cast<EditorSession*>(sessionObject);

    if (m_session == session) {
        return;
    }

    if (m_session) {
        disconnect(m_session, nullptr, this, nullptr);
    }

    m_session = session;

    if (m_session) {
        connect(m_session,
                &EditorSession::repaintRequested,
                this,
                qOverload<>(&EditorViewItem::update));

        connect(m_session,
                &EditorSession::cursorChanged,
                this,
                qOverload<>(&EditorViewItem::update));

        connect(m_session,
                &EditorSession::selectionChanged,
                this,
                qOverload<>(&EditorViewItem::update));

        connect(m_session,
                &EditorSession::scrollChanged,
                this,
                qOverload<>(&EditorViewItem::update));
    }

    emit sessionChanged();
    update();
}
```

### 7.3 EditorViewItem 输入流

```text
QKeyEvent / QMouseEvent / QWheelEvent / QInputMethodEvent
    ↓
EditorViewItem
    ↓
EditorSession::inputController()
    ↓
InputController
    ↓
EditorController
    ↓
DocumentModel / EditorState / ViewState
    ↓
EditorSession emits repaintRequested
    ↓
EditorViewItem::update()
```

### 7.4 EditorViewItem 尺寸变化

`EditorViewItem` 知道自己的屏幕尺寸，所以它负责把 viewport size 同步给 `ViewState`。

```cpp
void EditorViewItem::geometryChange(const QRectF& newGeometry,
                                    const QRectF& oldGeometry) {
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);

    if (!m_session) {
        return;
    }

    m_session->viewState()->viewportSize = newGeometry.size();
    m_session->controller()->updateVisibleRange();

    update();
}
```

---

## 8. Renderer 与 EditorViewItem 的关系

本项目选择方案 A：

```text
EditorSession owns Renderer
EditorViewItem references EditorSession
EditorViewItem calls session->renderer()->paint(...)
```

即：

```text
EditorViewItem = 渲染宿主 + 输入壳
Renderer       = 独立绘制逻辑层
```

### 8.1 为什么 Renderer 独立

不要把完整绘制逻辑直接写进 `EditorViewItem::paint()`。

错误方向：

```cpp
void EditorViewItem::paint(QPainter* painter) {
    // 画背景
    // 画行号
    // 画当前行
    // 画选区
    // 画搜索高亮
    // 画语法高亮
    // 画文本
    // 画光标
    // 画括号匹配
    // ...
}
```

这样会导致 `EditorViewItem` 同时负责：

```text
QML 属性
session 生命周期
focus
鼠标事件
键盘事件
输入法事件
尺寸变化
滚动同步
绘制背景
绘制文本
绘制行号
绘制选区
绘制光标
绘制高亮
```

最终变成巨大类。

正确方向：

```text
EditorViewItem 只作为 QML Item 入口
Renderer 负责真正怎么画
```

### 8.2 Renderer 负责

```text
绘制背景
绘制当前行
绘制行号
绘制选区
绘制搜索匹配
绘制语法高亮文本
绘制普通文本
绘制光标
绘制错误标记
绘制括号匹配
根据 ViewState 只绘制可见区域
```

### 8.3 Renderer 不负责

```text
不接收键盘事件
不接收鼠标事件
不修改 DocumentModel
不修改 EditorState
不修改 ViewState
不执行文件 IO
不启动异步任务
不触发语法解析
不直接依赖 QML
不持有 EditorViewItem*
```

### 8.4 推荐 Renderer 接口

```cpp
struct RenderContext {
    QRectF exposedRect;
    QSizeF viewportSize;
    qreal devicePixelRatio = 1.0;
};

class Renderer {
public:
    void paint(QPainter* painter,
               const RenderContext& context,
               const DocumentModel& document,
               const EditorState& editorState,
               const ViewState& viewState,
               const LayoutEngine& layout,
               const HighlightStore& highlights,
               const SearchResultStore& searchResults);

private:
    void drawBackground(QPainter* painter,
                        const RenderContext& context);

    void drawCurrentLine(QPainter* painter,
                         const RenderContext& context,
                         const EditorState& editorState,
                         const ViewState& viewState,
                         const LayoutEngine& layout);

    void drawLineNumbers(QPainter* painter,
                         const RenderContext& context,
                         const DocumentModel& document,
                         const ViewState& viewState,
                         const LayoutEngine& layout);

    void drawSelections(QPainter* painter,
                        const EditorState& editorState,
                        const ViewState& viewState,
                        const LayoutEngine& layout);

    void drawSearchResults(QPainter* painter,
                           const ViewState& viewState,
                           const LayoutEngine& layout,
                           const SearchResultStore& searchResults);

    void drawText(QPainter* painter,
                  const DocumentModel& document,
                  const ViewState& viewState,
                  const LayoutEngine& layout,
                  const HighlightStore& highlights);

    void drawCursor(QPainter* painter,
                    const EditorState& editorState,
                    const ViewState& viewState,
                    const LayoutEngine& layout);
};
```

### 8.5 EditorViewItem::paint 规则

`EditorViewItem::paint()` 只能做入口转发：

```cpp
void EditorViewItem::paint(QPainter* painter) {
    if (!m_session) {
        return;
    }

    RenderContext context;
    context.exposedRect = boundingRect();
    context.viewportSize = boundingRect().size();
    context.devicePixelRatio = window() ? window()->devicePixelRatio() : 1.0;

    m_session->renderer()->paint(
        painter,
        context,
        *m_session->document(),
        *m_session->editorState(),
        *m_session->viewState(),
        *m_session->layoutEngine(),
        *m_session->highlightStore(),
        *m_session->searchResultStore()
    );
}
```

### 8.6 Renderer 所属权

采用：

```text
EditorSession owns Renderer
```

原因：

```text
Renderer 与当前 session 的主题、布局、高亮、搜索结果关系紧密
EditorViewItem 应该保持轻量
后续如果更换 ViewItem 或增加预览视图，Renderer 仍然属于编辑会话
```

---

## 9. DocumentModel 职责

`DocumentModel` 表示文档内容和文档元信息。

### 9.1 DocumentModel 负责

```text
文本内容
文件路径
文件名
编码
换行符风格
revision
savedRevision
dirty 判断
文本查询
行列转换
replace / insert / remove
生成 ChangeSet
生成 TextSnapshot
```

### 9.2 DocumentModel 不负责

```text
不处理鼠标
不处理键盘
不处理滚动
不处理绘制
不直接使用 QFile
不创建线程
不直接执行异步任务
不保存 Cursor / Selection
```

### 9.3 推荐类结构

```cpp
class DocumentModel : public QObject {
    Q_OBJECT

public:
    void initialize(const LoadedDocument& loaded);

    int length() const;
    int lineCount() const;
    int revision() const;

    QString filePath() const;
    QString fileName() const;

    bool isDirty() const {
        return m_revision != m_savedRevision;
    }

    QString text(int offset, int length) const;
    QString lineText(int line) const;

    int lineFromOffset(int offset) const;
    int columnFromOffset(int offset) const;
    int offsetFromLineColumn(int line, int column) const;

    ChangeSet replace(int offset, int length, const QString& text);

    TextSnapshot createSnapshot() const;
    void markSaved(int savedRevision);

signals:
    void changed(const ChangeSet& changes);
    void dirtyChanged();

private:
    TextBuffer m_buffer;

    QString m_filePath;
    Encoding m_encoding;
    LineEnding m_lineEnding;

    int m_revision = 0;
    int m_savedRevision = 0;
};
```

### 9.4 dirty 规则

不要使用简单 bool 控制 dirty。

必须使用：

```cpp
bool DocumentModel::isDirty() const {
    return m_revision != m_savedRevision;
}
```

保存开始时 snapshot revision 可能是 10，保存过程中用户继续编辑到 revision 11。  
保存完成后只能 `markSaved(10)`，此时 `isDirty()` 仍然为 true。

---

## 10. EditorState 职责

`EditorState` 表示当前编辑窗口的编辑状态。

### 10.1 EditorState 负责

```text
光标
选区
多光标
preferredColumn
overwriteMode
输入状态
```

### 10.2 EditorState 不负责

```text
不保存文本内容
不读写文件
不绘制
不滚动
不解析
```

### 10.3 SelectionRange 作为核心光标模型

建议使用 `anchor + head` 模型：

```cpp
struct SelectionRange {
    int anchor = 0;
    int head = 0;

    int start() const {
        return std::min(anchor, head);
    }

    int end() const {
        return std::max(anchor, head);
    }

    bool isEmpty() const {
        return anchor == head;
    }

    int cursorOffset() const {
        return head;
    }
};
```

空选区时：

```text
anchor == head
```

非空选区时：

```text
anchor != head
```

这种设计天然支持：

```text
普通光标
普通选区
反向选区
Shift + 方向键
鼠标拖选
多光标
多选区
```

---

## 11. ViewState 职责

`ViewState` 表示当前窗口的视口状态。

### 11.1 ViewState 负责

```text
scrollX
scrollY
viewportSize
firstVisibleLine
lastVisibleLine
```

### 11.2 ViewState 不负责

```text
不保存文本内容
不处理键盘输入
不处理文件 IO
不绘制
不解析
```

滚动操作只修改 `ViewState`。

---

## 12. EditorController 职责

`EditorController` 是单个 session 内部的调度中心。

### 12.1 EditorController 负责

```text
插入文本
删除文本
移动光标
更新选区
执行 Command
undo / redo
滚动
确保光标可见
通知 LayoutEngine 失效
通知 ParserService 解析
请求重绘
```

### 12.2 EditorController 不负责

```text
不打开文件
不关闭文件
不保存文件
不直接 QFile 读写
不直接创建线程
不绘制
不做复杂文本渲染
```

### 12.3 推荐接口

```cpp
class EditorController : public QObject {
    Q_OBJECT

public:
    void insertText(const QString& text);
    void deleteBackward();
    void deleteForward();

    void moveCursorLeft(bool select);
    void moveCursorRight(bool select);
    void moveCursorUp(bool select);
    void moveCursorDown(bool select);

    void setCursorFromPoint(QPointF point, bool select);
    void updateSelectionFromPoint(QPointF point);

    void scrollBy(double dx, double dy);
    void updateVisibleRange();

    void undo();
    void redo();

signals:
    void repaintRequested();

private:
    void executeCommand(std::unique_ptr<EditCommand> command);
    void ensureCursorVisible();

private:
    DocumentModel* m_document = nullptr;
    EditorState* m_editorState = nullptr;
    ViewState* m_viewState = nullptr;
    LayoutEngine* m_layout = nullptr;
    ParserService* m_parser = nullptr;
    UndoManager* m_undoManager = nullptr;
};
```

---

## 13. InputController 职责

`InputController` 解释 Qt 输入事件。

### 13.1 InputController 负责

```text
把 QKeyEvent 转成编辑意图
把 QMouseEvent 转成点击/拖选意图
把 QWheelEvent 转成滚动意图
把 QInputMethodEvent 转成输入法提交意图
识别快捷键
调用 EditorController
```

### 13.2 InputController 不负责

```text
不直接修改 TextBuffer
不直接修改 DocumentModel
不绘制
不保存文件
不管理 session
```

事件链路：

```text
EditorViewItem
    ↓
InputController
    ↓
EditorController
```

---

## 14. Command 与 UndoManager

所有会修改文本的行为应通过 `EditCommand`。

### 14.1 Command 负责

```text
一次可撤销文本修改
记录修改前 selection
记录修改后 selection
redo 修改 DocumentModel + EditorState
undo 恢复 DocumentModel + EditorState
```

### 14.2 Command 不负责

```text
不处理鼠标键盘事件
不处理文件 IO
不绘制
不直接启动解析
不直接操作 ViewState
```

### 14.3 推荐接口

```cpp
class EditCommand {
public:
    virtual ~EditCommand() = default;

    virtual ChangeSet redo(DocumentModel& document,
                           EditorState& state) = 0;

    virtual ChangeSet undo(DocumentModel& document,
                           EditorState& state) = 0;

    virtual bool canMergeWith(const EditCommand& other) const {
        return false;
    }

    virtual void mergeWith(const EditCommand& other) {
        Q_UNUSED(other);
    }
};
```

执行入口只能是：

```text
EditorController::executeCommand(...)
```

不要让 `InputController`、`Renderer`、`DocumentModel` 直接执行 command。

---

## 15. DocumentIO 文件 IO 层

`DocumentIO` 独立负责文件读写。

### 15.1 DocumentIO 负责

```text
打开文件
读取 bytes
检测编码
解码文本
检测换行符
保存文件
另存为
写入临时文件
替换目标文件
返回 LoadResult / SaveResult
```

### 15.2 DocumentIO 不负责

```text
不保存光标
不保存选区
不修改 EditorState
不修改 ViewState
不绘制
不管理最多 4 个窗口
不检查重名文件
```

### 15.3 推荐接口

```cpp
class DocumentIO : public QObject {
    Q_OBJECT

public:
    explicit DocumentIO(AsyncTaskService* async, QObject* parent = nullptr);

    void loadFileAsync(const QString& filePath);
    void saveFileAsync(const TextSnapshot& snapshot);

signals:
    void loadFinished(const LoadResult& result);
    void saveFinished(const SaveResult& result);

private:
    AsyncTaskService* m_async = nullptr;
};
```

打开文件由 `EditorWorkspace` 调用。  
保存文件由 `EditorWorkspace` 选择 session，`EditorSession` 生成 snapshot，再交给 `DocumentIO`。

---

## 16. AsyncTaskService 异步任务层

大文件场景必须独立异步任务层。

### 16.1 AsyncTaskService 负责

```text
提交后台任务
管理任务 ID
管理任务类型
管理任务归属 session
管理任务 revision
任务完成后回到主线程派发结果
```

### 16.2 AsyncTaskService 不负责

```text
不解析 C++
不绘制文本
不修改 DocumentModel
不修改 EditorState
不处理用户输入
不直接操作 QML
```

### 16.3 异步规则

后台线程只能处理：

```text
bytes
snapshot
不可变输入数据
计算结果
```

后台线程禁止：

```text
直接调用 DocumentModel::replace()
直接修改 EditorState
直接修改 ViewState
直接调用 Renderer
直接调用 EditorViewItem::update()
直接操作 QML 对象
```

所有后台结果必须带 revision：

```cpp
struct ParseResult {
    int sessionId = -1;
    int revision = -1;
    int startLine = 0;
    int endLine = 0;
    QVector<Token> tokens;
};
```

应用后台结果前必须校验：

```cpp
if (result.revision != m_document->revision()) {
    return;
}
```

---

## 17. LayoutEngine 职责

`LayoutEngine` 负责坐标转换和可见区域计算。

### 17.1 LayoutEngine 负责

```text
offset → line/column
line/column → offset
offset → cursor rect
point → offset
selection range → selection rects
line → y
y → line
计算可见行
缓存行布局
根据 ChangeSet 失效缓存
```

### 17.2 LayoutEngine 不负责

```text
不处理键盘
不处理鼠标
不修改文本
不修改光标
不绘制
不保存文件
```

第一版建议：

```text
等宽字体
固定行高
不自动换行
```

后续再扩展：

```text
Tab 宽度
非等宽字体
软换行
复杂 Unicode
双宽字符
Emoji
```

---

## 18. ParserService 与 HighlightStore

### 18.1 ParserService 负责

```text
监听 DocumentModel changed
根据 ChangeSet 判断受影响区域
创建 snapshot
同步或异步解析
返回 token / highlight result
更新 HighlightStore
发出 highlightChanged
```

### 18.2 ParserService 不负责

```text
不修改文本
不修改光标
不修改选区
不绘制
不处理输入
```

`HighlightStore` 只保存高亮结果。

Renderer 读取 `HighlightStore`，但不修改它。

---

## 19. SearchService 与 SearchResultStore

### 19.1 SearchService 负责

```text
全文搜索
增量搜索
异步搜索大文件
返回 SearchResult
检查 revision
更新 SearchResultStore
```

### 19.2 SearchService 不负责

```text
不修改文本
不修改光标
不绘制
不保存文件
```

Renderer 读取 `SearchResultStore` 绘制搜索结果。

---

## 20. 典型流程

### 20.1 打开文件

```text
QML open button
    ↓
EditorWorkspace::openFile(fileUrl)
    ↓
检查最多 4 个窗口
    ↓
检查是否有同名文件
    ↓
DocumentIO::loadFileAsync(filePath)
    ↓
AsyncTaskService 后台读取 / 解码 / 检测换行符
    ↓
主线程收到 LoadResult
    ↓
EditorWorkspace::beginInsertRows
    ↓
创建 EditorSession
    ↓
EditorSession::initialize(loadedDocument)
    ↓
EditorWorkspace::endInsertRows
    ↓
setActiveIndex(newRow)
```

### 20.2 保存文件

```text
QML save button / Ctrl + S
    ↓
EditorWorkspace::saveActiveSession()
    ↓
active EditorSession::createSaveSnapshot()
    ↓
DocumentIO::saveFileAsync(snapshot)
    ↓
AsyncTaskService 后台编码 / 写临时文件 / 替换目标文件
    ↓
主线程收到 SaveResult
    ↓
如果 savedRevision 合法，DocumentModel::markSaved(savedRevision)
    ↓
emit dirtyChanged
```

### 20.3 输入字符

```text
QKeyEvent
    ↓
EditorViewItem::keyPressEvent
    ↓
EditorSession::inputController()->keyPress(event)
    ↓
InputController 判断普通文本输入
    ↓
EditorController::insertText(text)
    ↓
创建 InsertTextCommand
    ↓
EditorController::executeCommand(command)
    ↓
command->redo(DocumentModel, EditorState)
    ↓
DocumentModel 修改 TextBuffer
    ↓
EditorState 更新 cursor / selection
    ↓
返回 ChangeSet
    ↓
UndoManager 保存 command
    ↓
LayoutEngine invalidate
    ↓
ParserService scheduleParse
    ↓
EditorSession emits repaintRequested
    ↓
EditorViewItem::update()
```

### 20.4 鼠标点击

```text
MousePress
    ↓
EditorViewItem::mousePressEvent
    ↓
emit activated / forceActiveFocus
    ↓
InputController::mousePress
    ↓
EditorController::setCursorFromPoint(point, select)
    ↓
LayoutEngine::positionAt(point)
    ↓
EditorState 更新 primary selection
    ↓
EditorSession emits cursorChanged / repaintRequested
    ↓
EditorViewItem::update()
```

### 20.5 鼠标拖选

```text
MousePress
    ↓
记录 anchor

MouseMove
    ↓
LayoutEngine::positionAt(point)
    ↓
EditorState 更新 selection.head
    ↓
repaintRequested

MouseRelease
    ↓
结束选择
```

### 20.6 滚动

```text
WheelEvent
    ↓
EditorViewItem::wheelEvent
    ↓
InputController::wheel
    ↓
EditorController::scrollBy(dx, dy)
    ↓
ViewState.scrollX / scrollY 改变
    ↓
LayoutEngine 更新 visible lines
    ↓
EditorSession emits scrollChanged / repaintRequested
    ↓
EditorViewItem::update()
```

### 20.7 绘制

```text
QML SceneGraph 请求绘制
    ↓
EditorViewItem::paint(QPainter*)
    ↓
创建 RenderContext
    ↓
session->renderer()->paint(...)
    ↓
Renderer 读取：
        DocumentModel
        EditorState
        ViewState
        LayoutEngine
        HighlightStore
        SearchResultStore
    ↓
Renderer 绘制：
        background
        current line
        line numbers
        selections
        search results
        highlighted text
        cursor
```

---

## 21. QML 使用方式

`main.cpp`：

```cpp
qmlRegisterType<EditorViewItem>(
    "LargeEditor",
    1,
    0,
    "EditorViewItem"
);

EditorWorkspace editorWorkspace;

engine.rootContext()->setContextProperty(
    "editorWorkspace",
    &editorWorkspace
);
```

QML：

```qml
Repeater {
    model: editorWorkspace

    delegate: EditorPane {
        session: model.session
        fileName: model.fileName
        dirty: model.dirty
        active: model.active

        onClicked: {
            editorWorkspace.activeIndex = index
        }
    }
}
```

`EditorPane.qml`：

```qml
Item {
    id: root

    property var session
    property string fileName
    property bool dirty
    property bool active

    EditorViewItem {
        id: editorView
        anchors.fill: parent
        session: root.session
        focus: root.active

        onActivated: {
            editorWorkspace.activeIndex = index
        }
    }
}
```

---

## 22. 推荐目录结构

```text
src/
  main.cpp

  workspace/
    EditorWorkspace.h
    EditorWorkspace.cpp

  session/
    EditorSession.h
    EditorSession.cpp

  qmlitems/
    EditorViewItem.h
    EditorViewItem.cpp

  io/
    DocumentIO.h
    DocumentIO.cpp
    LoadedDocument.h
    LoadResult.h
    SaveResult.h
    TextSnapshot.h
    EncodingDetector.h
    LineEndingDetector.h

  async/
    AsyncTaskService.h
    AsyncTaskService.cpp
    TaskId.h
    TaskInfo.h

  document/
    DocumentModel.h
    DocumentModel.cpp
    TextBuffer.h
    TextBuffer.cpp
    PieceTable.h
    PieceTable.cpp
    LineIndex.h
    LineIndex.cpp
    ChangeSet.h

  state/
    EditorState.h
    EditorState.cpp
    Cursor.h
    SelectionRange.h
    SelectionSet.h
    ViewState.h
    ViewState.cpp

  controller/
    EditorController.h
    EditorController.cpp
    InputController.h
    InputController.cpp
    CursorService.h
    CursorService.cpp

  commands/
    EditCommand.h
    InsertTextCommand.h
    DeleteRangeCommand.h
    ReplaceSelectionCommand.h
    UndoManager.h
    UndoManager.cpp

  layout/
    LayoutEngine.h
    LayoutEngine.cpp
    LineLayout.h

  rendering/
    Renderer.h
    Renderer.cpp
    RenderContext.h
    PaintTheme.h

  parsing/
    ParserService.h
    ParserService.cpp
    HighlightStore.h
    Token.h

  search/
    SearchService.h
    SearchService.cpp
    SearchResultStore.h

qml/
  Main.qml
  EditorWorkspaceView.qml
  EditorPane.qml
  ToolBarView.qml
  StatusBarView.qml
```

---

## 23. 强制依赖规则

### 23.1 允许依赖

```text
QML
    → EditorWorkspace
    → EditorViewItem

EditorWorkspace
    → EditorSession
    → DocumentIO
    → AsyncTaskService

EditorViewItem
    → EditorSession

EditorSession
    → DocumentModel
    → EditorState
    → ViewState
    → EditorController
    → InputController
    → LayoutEngine
    → Renderer
    → ParserService
    → SearchService
    → UndoManager

EditorController
    → DocumentModel
    → EditorState
    → ViewState
    → LayoutEngine
    → ParserService
    → UndoManager

Renderer
    → DocumentModel
    → EditorState
    → ViewState
    → LayoutEngine
    → HighlightStore
    → SearchResultStore
```

### 23.2 禁止依赖

```text
DocumentModel 禁止依赖 EditorViewItem
DocumentModel 禁止依赖 Renderer
DocumentModel 禁止依赖 QML
DocumentModel 禁止直接使用 QFile
DocumentModel 禁止创建线程

Renderer 禁止依赖 EditorViewItem
Renderer 禁止依赖 QML
Renderer 禁止修改 DocumentModel
Renderer 禁止修改 EditorState
Renderer 禁止修改 ViewState
Renderer 禁止启动异步任务

EditorSession 禁止依赖 EditorViewItem

EditorController 禁止打开/关闭/保存文件
EditorController 禁止直接使用 QFile
EditorController 禁止直接创建线程
EditorController 禁止绘制

InputController 禁止直接修改 TextBuffer

AsyncTaskService 禁止修改业务对象
后台线程禁止直接修改 DocumentModel / EditorState / ViewState
```

---

## 24. Codex 重构规则清单

Codex 修改代码时必须遵守：

```text
1. EditorWorkspace 必须继承 QAbstractListModel。
2. 不再新增 EditorWorkspaceBackend。
3. 不再新增 EditorSessionModel。
4. EditorWorkspace 负责最多 4 个 session 管理。
5. EditorWorkspace 负责禁止打开重名文件。
6. EditorWorkspace 持有 DocumentIO 和 AsyncTaskService。
7. EditorSession 表示一个窗口的完整编辑上下文。
8. EditorSession owns Renderer。
9. EditorViewItem 不拥有 EditorSession，只引用 EditorSession。
10. EditorViewItem 使用 QPointer<EditorSession>。
11. EditorViewItem 是输入壳和绘制宿主，不是完整渲染层。
12. EditorViewItem::paint() 只创建 RenderContext 并调用 Renderer::paint。
13. Renderer 独立实现具体绘制逻辑。
14. Renderer 不依赖 QML，不依赖 EditorViewItem。
15. Renderer 只读 DocumentModel / EditorState / ViewState / LayoutEngine / HighlightStore / SearchResultStore。
16. DocumentModel 不保存 Cursor / Selection。
17. Cursor / Selection 属于 EditorState。
18. 滚动和 viewport 属于 ViewState。
19. 文件读写只能放在 DocumentIO。
20. 异步调度只能放在 AsyncTaskService 或使用它的服务类中。
21. 后台线程只能处理 snapshot 或不可变数据。
22. 后台结果应用前必须检查 revision。
23. 普通输入、删除、光标移动、选区变化保持同步。
24. 大文件打开、保存、搜索、复杂解析使用异步。
25. 所有修改文本的行为必须通过 EditCommand。
26. EditCommand 由 EditorController 执行。
27. UndoManager 管理 command 栈。
28. QAbstractListModel 插入删除 session 必须使用 begin/end rows。
29. QML 只负责 UI 外壳，不直接操作 TextBuffer。
30. 不允许把大文件编辑核心建立在 QML TextArea 上。
```

---

## 25. 当前推荐实现阶段

### 第一阶段：Workspace + Session + QML 四窗口

```text
EditorWorkspace : QAbstractListModel
EditorSession
QML Repeater 显示最多 4 个 EditorPane
打开文件
禁止重名文件
activeIndex
```

### 第二阶段：EditorViewItem + Renderer 自绘显示

```text
EditorViewItem
Renderer
DocumentModel
TextBuffer
ViewState
滚动显示可见行
```

先采用：

```text
等宽字体
固定行高
不自动换行
无高亮
```

### 第三阶段：输入、光标、选区

```text
InputController
EditorController
EditorState
LayoutEngine::positionAt
LayoutEngine::cursorRect
```

### 第四阶段：编辑命令和撤销重做

```text
EditCommand
InsertTextCommand
DeleteRangeCommand
ReplaceSelectionCommand
UndoManager
```

### 第五阶段：异步 IO

```text
DocumentIO
AsyncTaskService
TextSnapshot
revision / savedRevision
```

### 第六阶段：搜索和高亮

```text
SearchService
ParserService
HighlightStore
SearchResultStore
Renderer 绘制高亮和搜索结果
```

---

## 26. 最终结论

本项目最终采用：

```text
EditorWorkspace : QAbstractListModel
    owns DocumentIO
    owns AsyncTaskService
    owns EditorSession[最多 4 个]

EditorSession
    owns DocumentModel
    owns EditorState
    owns ViewState
    owns EditorController
    owns InputController
    owns LayoutEngine
    owns Renderer
    owns ParserService
    owns SearchService
    owns UndoManager

QML
    owns EditorViewItem

EditorViewItem
    references EditorSession
    forwards input events
    updates ViewState viewport size
    calls Renderer::paint

Renderer
    independent rendering layer
    owned by EditorSession
    no QML dependency
    no EditorViewItem dependency
    read-only rendering
```

最重要的架构原则：

```text
EditorWorkspace 管多个窗口；
EditorSession 管一个窗口的完整上下文；
EditorViewItem 是 QML 输入和绘制宿主；
Renderer 是独立绘制逻辑层；
DocumentModel 管文本内容；
EditorState 管光标选区；
ViewState 管滚动视口；
DocumentIO 管文件读写；
AsyncTaskService 管后台任务；
EditorController 管单窗口编辑动作。
```
