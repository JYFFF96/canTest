QT += core gui widgets

TEMPLATE = app
TARGET = canTest
CONFIG += c++17
CONFIG -= app_bundle

SOURCES += main.cpp

win32 {
    DESTDIR = $$OUT_PWD/output
    DLL_PATH = $$PWD/libs/ControlCAN.dll
    exists($$DLL_PATH) {
        QMAKE_POST_LINK += $$QMAKE_COPY $$shell_path($$DLL_PATH) $$shell_path($$DESTDIR/ControlCAN.dll) $$escape_expand(\\n)
    }
}
