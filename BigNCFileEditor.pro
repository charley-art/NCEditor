QT += core gui qml quick quickcontrols2 concurrent

CONFIG += c++14

TEMPLATE = app
TARGET = BigNCFileEditor

EDITOR_CORE_ROOT = $$PWD
include($$EDITOR_CORE_ROOT/editor_core.pri)

SOURCES += src/main.cpp
RESOURCES += qml.qrc
