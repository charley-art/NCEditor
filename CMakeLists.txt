cmake_minimum_required(VERSION 3.16)

project(BigNCFileEditor LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt5 REQUIRED COMPONENTS
    Core Gui Qml Quick QuickControls2 Concurrent Test)

set(CORE_SOURCES
    src/workspace/EditorWorkspace.cpp
    src/session/EditorSession.cpp
    src/qmlitems/EditorViewItem.cpp
    src/io/DocumentIO.cpp
    src/document/DocumentModel.cpp
    src/document/PersistentRope.cpp
    src/cursor/EditorCursor.cpp
    src/editing/EditorError.cpp
    src/editing/EditorLimits.cpp
    src/tasks/WorkspaceTaskManager.cpp
    src/clipboard/EditorClipboard.cpp
    src/commands/EditCommand.cpp
    src/commands/UndoManager.cpp
    src/layout/EditorViewLayout.cpp
    src/rendering/RenderFrame.cpp
    src/rendering/Renderer.cpp
    src/decorations/TextDecorationStore.cpp
    src/parsing/ParserService.cpp
    src/search/SearchEngine.cpp
    src/search/CurrentFindSession.cpp
)

set(CORE_HEADERS
    src/workspace/EditorWorkspace.h
    src/session/EditorSession.h
    src/qmlitems/EditorViewItem.h
    src/io/DocumentIO.h
    src/io/DocumentTransfer.h
    src/document/DocumentModel.h
    src/document/PersistentRope.h
    src/document/TextDocumentReader.h
    src/cursor/EditorCursor.h
    src/editing/EditorError.h
    src/editing/EditTypes.h
    src/editing/EditorLimits.h
    src/tasks/WorkspaceTaskManager.h
    src/clipboard/EditorClipboard.h
    src/commands/EditCommand.h
    src/commands/UndoManager.h
    src/layout/EditorViewLayout.h
    src/rendering/RenderFrame.h
    src/rendering/Renderer.h
    src/decorations/TextDecoration.h
    src/decorations/TextDecorationStore.h
    src/parsing/ParserService.h
    src/search/SearchEngine.h
    src/search/CurrentFindSession.h
)

add_executable(BigNCFileEditor
    src/main.cpp
    ${CORE_SOURCES}
    ${CORE_HEADERS}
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

enable_testing()

add_executable(editor_core_tests
    ${CORE_SOURCES}
    ${CORE_HEADERS}
    tests/tst_editorcore.cpp
    tests/tst_architecture.cpp
)

target_include_directories(editor_core_tests PRIVATE src)

target_link_libraries(editor_core_tests PRIVATE
    Qt5::Core
    Qt5::Gui
    Qt5::Qml
    Qt5::Quick
    Qt5::QuickControls2
    Qt5::Concurrent
    Qt5::Test
)

add_test(NAME editor_core_tests COMMAND editor_core_tests)
set_tests_properties(editor_core_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)

add_executable(editor_render_benchmark
    ${CORE_SOURCES}
    ${CORE_HEADERS}
    tests/render_pipeline_benchmark.cpp
    qml.qrc
)

target_include_directories(editor_render_benchmark PRIVATE src)

target_link_libraries(editor_render_benchmark PRIVATE
    Qt5::Core
    Qt5::Gui
    Qt5::Qml
    Qt5::Quick
    Qt5::QuickControls2
    Qt5::Concurrent
)
