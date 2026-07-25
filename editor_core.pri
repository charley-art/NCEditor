isEmpty(EDITOR_CORE_ROOT) {
    error(EDITOR_CORE_ROOT must point to the project root before including editor_core.pri)
}

INCLUDEPATH += $$EDITOR_CORE_ROOT/src

SOURCES += \
    $$EDITOR_CORE_ROOT/src/workspace/EditorWorkspace.cpp \
    $$EDITOR_CORE_ROOT/src/session/EditorSession.cpp \
    $$EDITOR_CORE_ROOT/src/session/EditorSessionStorage.cpp \
    $$EDITOR_CORE_ROOT/src/qmlitems/EditorViewItem.cpp \
    $$EDITOR_CORE_ROOT/src/io/DocumentIO.cpp \
    $$EDITOR_CORE_ROOT/src/async/AsyncTaskService.cpp \
    $$EDITOR_CORE_ROOT/src/document/DocumentModel.cpp \
    $$EDITOR_CORE_ROOT/src/document/PersistentRope.cpp \
    $$EDITOR_CORE_ROOT/src/document/LineIndex.cpp \
    $$EDITOR_CORE_ROOT/src/document/PieceTable.cpp \
    $$EDITOR_CORE_ROOT/src/cursor/EditorCursor.cpp \
    $$EDITOR_CORE_ROOT/src/editing/EditorLimits.cpp \
    $$EDITOR_CORE_ROOT/src/tasks/WorkspaceTaskGate.cpp \
    $$EDITOR_CORE_ROOT/src/clipboard/TextSliceMimeData.cpp \
    $$EDITOR_CORE_ROOT/src/commands/UndoManager.cpp \
    $$EDITOR_CORE_ROOT/src/layout/EditorViewLayout.cpp \
    $$EDITOR_CORE_ROOT/src/rendering/Renderer.cpp \
    $$EDITOR_CORE_ROOT/src/parsing/ParserService.cpp \
    $$EDITOR_CORE_ROOT/src/parsing/HighlightStore.cpp \
    $$EDITOR_CORE_ROOT/src/search/SearchEngine.cpp \
    $$EDITOR_CORE_ROOT/src/search/SearchState.cpp

HEADERS += \
    $$EDITOR_CORE_ROOT/src/workspace/EditorWorkspace.h \
    $$EDITOR_CORE_ROOT/src/session/EditorSession.h \
    $$EDITOR_CORE_ROOT/src/qmlitems/EditorViewItem.h \
    $$EDITOR_CORE_ROOT/src/io/DocumentIO.h \
    $$EDITOR_CORE_ROOT/src/io/LoadedDocument.h \
    $$EDITOR_CORE_ROOT/src/io/LoadResult.h \
    $$EDITOR_CORE_ROOT/src/io/SaveResult.h \
    $$EDITOR_CORE_ROOT/src/io/TextSnapshot.h \
    $$EDITOR_CORE_ROOT/src/async/AsyncTaskService.h \
    $$EDITOR_CORE_ROOT/src/document/DocumentModel.h \
    $$EDITOR_CORE_ROOT/src/document/PersistentRope.h \
    $$EDITOR_CORE_ROOT/src/document/LineIndex.h \
    $$EDITOR_CORE_ROOT/src/document/PieceTable.h \
    $$EDITOR_CORE_ROOT/src/document/StorageCompactionCandidate.h \
    $$EDITOR_CORE_ROOT/src/document/TextSlice.h \
    $$EDITOR_CORE_ROOT/src/document/TextDocumentReader.h \
    $$EDITOR_CORE_ROOT/src/document/ChangeSet.h \
    $$EDITOR_CORE_ROOT/src/cursor/EditorCursor.h \
    $$EDITOR_CORE_ROOT/src/editing/EditResult.h \
    $$EDITOR_CORE_ROOT/src/editing/EditorLimits.h \
    $$EDITOR_CORE_ROOT/src/tasks/WorkspaceTaskGate.h \
    $$EDITOR_CORE_ROOT/src/state/SelectionRange.h \
    $$EDITOR_CORE_ROOT/src/clipboard/TextSliceMimeData.h \
    $$EDITOR_CORE_ROOT/src/commands/EditCommand.h \
    $$EDITOR_CORE_ROOT/src/commands/ReplaceCommand.h \
    $$EDITOR_CORE_ROOT/src/commands/MultiReplaceCommand.h \
    $$EDITOR_CORE_ROOT/src/commands/UndoManager.h \
    $$EDITOR_CORE_ROOT/src/layout/EditorViewLayout.h \
    $$EDITOR_CORE_ROOT/src/layout/VisibleTextRange.h \
    $$EDITOR_CORE_ROOT/src/rendering/Renderer.h \
    $$EDITOR_CORE_ROOT/src/rendering/RenderContext.h \
    $$EDITOR_CORE_ROOT/src/parsing/ParserService.h \
    $$EDITOR_CORE_ROOT/src/parsing/HighlightStore.h \
    $$EDITOR_CORE_ROOT/src/parsing/Token.h \
    $$EDITOR_CORE_ROOT/src/search/SearchEngine.h \
    $$EDITOR_CORE_ROOT/src/search/SearchState.h \
    $$EDITOR_CORE_ROOT/src/search/SearchTypes.h
