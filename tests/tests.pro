QT += core gui qml quick testlib concurrent

CONFIG += c++14 console testcase
CONFIG -= app_bundle

TEMPLATE = app
TARGET = editor_core_tests

EDITOR_CORE_ROOT = $$clean_path($$PWD/..)
include($$EDITOR_CORE_ROOT/editor_core.pri)

SOURCES += \
    tst_editorcore.cpp \
    tst_architecture.cpp
