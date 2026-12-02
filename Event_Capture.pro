QT       += core gui network

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

CONFIG += c++14

# Qt Creator shadow builds can place the executable outside the project.
PROJECT_CONFIG_PATH = $$relative_path($$_PRO_FILE_PWD_/config/config.ini, $$OUT_PWD)
DEFINES += "EVENT_CAPTURE_PROJECT_CONFIG=\\\"$$PROJECT_CONFIG_PATH\\\""

# The following define makes your compiler emit warnings if you use
# any Qt feature that has been marked deprecated (the exact warnings
# depend on your compiler). Please consult the documentation of the
# deprecated API in order to know how to port your code away from it.
DEFINES += QT_DEPRECATED_WARNINGS

# You can also make your code fail to compile if it uses deprecated APIs.
# In order to do so, uncomment the following line.
# You can also select to disable deprecated APIs only up to a certain version of Qt.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

INCLUDEPATH += /usr/local/include/opencv4
LIBS += -L/usr/local/lib
exists(/usr/local/lib/libopencv_world.so)|exists(/usr/local/lib/libopencv_world.a) {
    LIBS += -lopencv_world
} else {
    LIBS += -lopencv_imgproc -lopencv_core
}

SOURCES += \
    archivewriter.cpp \
    cliprecorder.cpp \
    filesensorsource.cpp \
    main.cpp \
    mainwindow.cpp \
    missioncontroller.cpp \
    missionlogic.cpp \
    missionprocessor.cpp \
    missionwidget.cpp \
    sensorarchive.cpp \
    sensordata.cpp \
    videowidget.cpp \
    vlmcontroller.cpp \
    workmanager.cpp

HEADERS += \
    archivewriter.h \
    capturediagnostics.h \
    cliprecorder.h \
    filesensorsource.h \
    mainwindow.h \
    missioncontroller.h \
    missionlogic.h \
    missionprocessor.h \
    missionwidget.h \
    sensorarchive.h \
    sensordata.h \
    videowidget.h \
    vlmcontroller.h \
    workmanager.h

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target
