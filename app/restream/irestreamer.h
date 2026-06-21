#pragma once

#include <QObject>
#include "restreamconfig.h"

struct AVFrame;

class IRestreamer : public QObject {
    Q_OBJECT
public:
    explicit IRestreamer(QObject* parent = nullptr) : QObject(parent) {}
    virtual ~IRestreamer() = default;

    virtual bool start(const RestreamChannelConfig& config,
                       int videoFormat, int width, int height,
                       int frameRate) = 0;

    virtual void pushEncodedData(const uint8_t* data, int size,
                                  bool isKeyFrame, int64_t pts) = 0;

    virtual void pushDecodedFrame(AVFrame* frame) = 0;

    virtual void stop() = 0;
    virtual bool isRunning() const = 0;
    virtual int64_t bytesSent() const = 0;
    virtual int droppedFrames() const = 0;

signals:
    void statusChanged(const QString& status);
    void errorOccurred(const QString& message);
    void statsUpdated(int64_t bytesSent, int droppedFrames);
};
