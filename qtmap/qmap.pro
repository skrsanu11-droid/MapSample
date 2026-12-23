QT += core gui widgets qml quick quickwidgets sql
CONFIG += c++11
TEMPLATE = app
TARGET = qmap-detail
SOURCES += main.cpp mapcanvas.cpp vectorrenderer.cpp windowslocation.cpp
HEADERS += mapcanvas.h vectorrenderer.h windowslocation.h
LIBS += -lz
win32:LIBS += -lole32 -luuid
RESOURCES += map.qrc

