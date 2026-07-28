isEmpty(EDITOR_CORE_ROOT) {
    error(EDITOR_CORE_ROOT must point to the project root before including editor_core.pri)
}

INCLUDEPATH += $$EDITOR_CORE_ROOT/src

SOURCES += \
    $$EDITOR_CORE_ROOT/src/workspace/EditorWorkspace.cpp \
    $$EDITOR_CORE_ROOT/src/session/EditorSession.cpp \
    $$EDITOR_CORE_ROOT/src/qmlitems/EditorViewItem.cpp \
    $$EDITOR_CORE_ROOT/src/io/DocumentIO.cpp \
    $$EDITOR_CORE_ROOT/src/document/DocumentModel.cpp \
    $$EDITOR_CORE_ROOT/src/document/PersistentRope.cpp \
    $$EDITOR_CORE_ROOT/src/cursor/EditorCursor.cpp \
    $$EDITOR_CORE_ROOT/src/editing/EditorError.cpp \
    $$EDITOR_CORE_ROOT/src/editing/EditorLimits.cpp \
    $$EDITOR_CORE_ROOT/src/tasks/WorkspaceTaskManager.cpp \
    $$EDITOR_CORE_ROOT/src/clipboard/EditorClipboard.cpp \
    $$EDITOR_CORE_ROOT/src/commands/EditCommand.cpp \
    $$EDITOR_CORE_ROOT/src/commands/UndoManager.cpp \
    $$EDITOR_CORE_ROOT/src/layout/EditorViewLayout.cpp \
    $$EDITOR_CORE_ROOT/src/rendering/RenderFrame.cpp \
    $$EDITOR_CORE_ROOT/src/rendering/Renderer.cpp \
    $$EDITOR_CORE_ROOT/src/decorations/TextDecorationStore.cpp \
    $$EDITOR_CORE_ROOT/src/parsing/ParserService.cpp \
    $$EDITOR_CORE_ROOT/src/search/SearchEngine.cpp \
    $$EDITOR_CORE_ROOT/src/search/CurrentFindSession.cpp

HEADERS += \
    $$EDITOR_CORE_ROOT/src/workspace/EditorWorkspace.h \
    $$EDITOR_CORE_ROOT/src/session/EditorSession.h \
    $$EDITOR_CORE_ROOT/src/qmlitems/EditorViewItem.h \
    $$EDITOR_CORE_ROOT/src/io/DocumentIO.h \
    $$EDITOR_CORE_ROOT/src/io/DocumentTransfer.h \
    $$EDITOR_CORE_ROOT/src/document/DocumentModel.h \
    $$EDITOR_CORE_ROOT/src/document/PersistentRope.h \
    $$EDITOR_CORE_ROOT/src/document/TextDocumentReader.h \
    $$EDITOR_CORE_ROOT/src/cursor/EditorCursor.h \
    $$EDITOR_CORE_ROOT/src/editing/EditorError.h \
    $$EDITOR_CORE_ROOT/src/editing/EditTypes.h \
    $$EDITOR_CORE_ROOT/src/editing/EditorLimits.h \
    $$EDITOR_CORE_ROOT/src/tasks/WorkspaceTaskManager.h \
    $$EDITOR_CORE_ROOT/src/clipboard/EditorClipboard.h \
    $$EDITOR_CORE_ROOT/src/commands/EditCommand.h \
    $$EDITOR_CORE_ROOT/src/commands/UndoManager.h \
    $$EDITOR_CORE_ROOT/src/layout/EditorViewLayout.h \
    $$EDITOR_CORE_ROOT/src/rendering/RenderFrame.h \
    $$EDITOR_CORE_ROOT/src/rendering/Renderer.h \
    $$EDITOR_CORE_ROOT/src/decorations/TextDecoration.h \
    $$EDITOR_CORE_ROOT/src/decorations/TextDecorationStore.h \
    $$EDITOR_CORE_ROOT/src/parsing/ParserService.h \
    $$EDITOR_CORE_ROOT/src/search/SearchEngine.h \
    $$EDITOR_CORE_ROOT/src/search/CurrentFindSession.h
