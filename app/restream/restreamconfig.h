#pragma once

#include <QString>

enum class RestreamProtocol {
    SRT,
    RTMP,
    RTSP,
    UDP,
    TCP,
};

enum class RestreamMode {
    Passthrough,
    Transcode,
};

struct RestreamChannelConfig {
    QString id;
    bool enabled = false;
    RestreamProtocol protocol = RestreamProtocol::SRT;
    RestreamMode mode = RestreamMode::Passthrough;
    QString targetUrl;

    QString username;
    QString password;

    bool serverMode = false;

    int outputWidth = 0;
    int outputHeight = 0;
    int outputBitrate = 0;
    QString encoderName;

    int srtLatencyMs = 20;
    QString srtPassphrase;
};
