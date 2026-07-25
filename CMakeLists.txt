cmake_minimum_required(VERSION 3.16)

project(BigNCFileEditor LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt5 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Concurrent)

set(SOURCES
    src/main.cpp
    src/workspace/EditorWorkspace.cpp
    src/session/EditorSession.cpp
    src/session/EditorSessionStorage.cpp
    src/qmlitems/EditorViewItem.cpp
    src/io/DocumentIO.cpp
    src/async/AsyncTaskService.cpp
    src/document/DocumentModel.cpp
    src/document/PersistentRope.cpp
    src/document/LineIndex.cpp
    src/document/PieceTable.cpp
    src/cursor/EditorCursor.cpp
    src/editing/EditorLimits.cpp
    src/tasks/WorkspaceTaskGate.cpp
    src/clipboard/TextSliceMimeData.cpp
    src/commands/UndoManager.cpp
    src/layout/EditorViewLayout.cpp
    src/rendering/Renderer.cpp
    src/parsing/ParserService.cpp
    src/parsing/HighlightStore.cpp
    src/search/SearchEngine.cpp
    src/search/SearchState.cpp
)

set(HEADERS
    src/workspace/EditorWorkspace.h
    src/session/EditorSession.h
    src/qmlitems/EditorViewItem.h
    src/io/DocumentIO.h
    src/io/LoadedDocument.h
    src/io/LoadResult.h
    src/io/SaveResult.h
    src/io/TextSnapshot.h
    src/async/AsyncTaskService.h
    src/document/DocumentModel.h
    src/document/PersistentRope.h
    src/document/LineIndex.h
    src/document/PieceTable.h
    src/document/StorageCompactionCandidate.h
    src/document/TextSlice.h
    src/document/TextDocumentReader.h
    src/document/ChangeSet.h
    src/cursor/EditorCursor.h
    src/editing/EditResult.h
    src/editing/EditorLimits.h
    src/tasks/WorkspaceTaskGate.h
    src/state/SelectionRange.h
    src/clipboard/TextSliceMimeData.h
    src/commands/EditCommand.h
    src/commands/ReplaceCommand.h
    src/commands/MultiReplaceCommand.h
    src/commands/UndoManager.h
    src/layout/EditorViewLayout.h
    src/layout/VisibleTextRange.h
    src/rendering/Renderer.h
    src/rendering/RenderContext.h
    src/parsing/ParserService.h
    src/parsing/HighlightStore.h
    src/parsing/Token.h
    src/search/SearchEngine.h
    src/search/SearchState.h
    src/search/SearchTypes.h
)

add_executable(BigNCFileEditor
    ${SOURCES}
    ${HEADERS}
    qml.qrc
)

target_include_directories(BigNCFileEditor PRIVATE src)

target_link_libraries(BigNCFileEditor PRIVATE
    Qt5::Core
    Qt5::Gui
    Qt5::Qml
    Qt5::Quick
    Qt5::QuickControls2
    Qt5::Concurrent
)
