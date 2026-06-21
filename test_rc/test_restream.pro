TEMPLATE = app
CONFIG += console testcase c++17
CONFIG -= app_bundle

QT += core network testlib

TARGET = test_restream

INCLUDEPATH += $$PWD/../app
INCLUDEPATH += $$PWD/../app/restream

SOURCES += test_restream.cpp \
           ../app/restream/restreammanager.cpp \
           ../app/restream/ffmpegrestreamer.cpp

HEADERS += ../app/restream/restreamconfig.h \
           ../app/restream/irestreamer.h \
           ../app/restream/restreammanager.h \
           ../app/restream/ffmpegrestreamer.h

# Need Limelight.h for VIDEO_FORMAT_MASK_* in ffmpegrestreamer.cpp
INCLUDEPATH += $$PWD/../moonlight-common-c/moonlight-common-c/src

# FFmpeg
INCLUDEPATH += $$PWD/../libs/windows/include/x64
win32: LIBS += -L$$PWD/../libs/windows/lib/x64 -lavcodec -lavutil -lswscale
win32: LIBS += -lws2_32

DEFINES += HAVE_FFMPEG
