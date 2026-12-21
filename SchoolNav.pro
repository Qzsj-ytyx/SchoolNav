QT       += core gui widgets

greaterThan(QT_MAJOR_VERSION, 4): QT += core gui widgets

TARGET = SchoolNav
TEMPLATE = app
CONFIG += c++17 windows

SOURCES += \
    main.cpp \
    AppContext.cpp \
    TextMenu.cpp \
    MainWindow.Core.cpp \
    Panels.F1F2.cpp \
    Panels.G2.cpp \
    Panels.F4.cpp \
    Panels.G3.cpp \
    Panels.G4.cpp \
    Graph.cpp \
    DataLoader.cpp \
    MapWindow.cpp

HEADERS += \
    Graph.h \
    DataLoader.h \
    MapWindow.h \
    AppContext.h \
    AppUi.h \
    TextMenu.h \
    MainWindow.h

DESTDIR = $$PWD
OBJECTS_DIR = $$PWD/.obj
MOC_DIR = $$PWD/.moc
RCC_DIR = $$PWD/.rcc
