QT += core gui
CONFIG += console c++17 release console
CONFIG -= app_bundle
TEMPLATE = app
TARGET = GuardTest

QMAKE_CXXFLAGS += /utf-8 /Zc:__cplusplus /std:c++17 /permissive-
DEFINES += UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
LIBS += -luser32 -lshell32 -lole32 -loleaut32 -luuid -lpsapi -ladvapi32

INCLUDEPATH += ..
HEADERS += ../guard_service.h ../classifier.h
SOURCES += main.cpp ../models.cpp ../classifier.cpp ../guard_service.cpp