QT += core gui widgets
CONFIG += c++17 release
TEMPLATE = app
TARGET = FakeWin
QMAKE_CXXFLAGS += /utf-8 /Zc:__cplusplus /std:c++17 /permissive-
SOURCES += main.cpp