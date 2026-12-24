QT += core gui widgets

CONFIG += c++17 release console
TEMPLATE = app
TARGET = TomatoShot

DEFINES += UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
win32: LIBS += -luser32 -lshell32 -lole32 -loleaut32 -luuid -lpsapi -ladvapi32 -lversion -lwinmm

INCLUDEPATH += $$PWD/..

SOURCES += \
    ui_shots.cpp \
    ../mainwindow.cpp \
    ../models.cpp \
    ../storage.cpp \
    ../theme.cpp \
    ../classifier.cpp \
    ../guard_service.cpp \
    ../widgets.cpp \
    ../sound.cpp

HEADERS += \
    ../mainwindow.h \
    ../models.h \
    ../storage.h \
    ../theme.h \
    ../classifier.h \
    ../guard_service.h \
    ../widgets.h \
    ../sound.h

msvc {
    QMAKE_CFLAGS_RELEASE += /O2 /utf-8
    QMAKE_CXXFLAGS_RELEASE += /O2 /utf-8 /Zc:__cplusplus /std:c++17 /permissive-
    QMAKE_CFLAGS += /utf-8
    QMAKE_CXXFLAGS += /utf-8 /Zc:__cplusplus /std:c++17 /permissive-
}