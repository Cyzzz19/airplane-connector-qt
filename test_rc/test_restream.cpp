#include <QCoreApplication>
#include <QTest>
#include <QSettings>
#include <QUuid>
#include <QtDebug>

#include "restream/restreamconfig.h"
#include "restream/irestreamer.h"
#include "restream/restreammanager.h"
#include "restream/ffmpegrestreamer.h"

static const uint8_t k_TestNalu[] = {
    0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0x00, 0x0A,
    0xFA, 0x00, 0x01, 0x00, 0x10, 0x00, 0x00, 0x1E,
    0x00, 0x00, 0x00, 0x01, 0x68, 0xCE, 0x38, 0x80,
    0x00, 0x00, 0x00, 0x01, 0x65, 0x88, 0x80, 0x00,
};

class RestreamTest : public QObject
{
    Q_OBJECT

private slots:
    void cleanup()
    {
        RestreamManager::instance()->stopAll();
        for (const auto& id : RestreamManager::instance()->channelIds()) {
            RestreamManager::instance()->removeChannel(id);
        }
    }

    void testConfigRoundtrip()
    {
        RestreamChannelConfig cfg;
        cfg.id = "test-001";
        cfg.enabled = true;
        cfg.protocol = RestreamProtocol::UDP;
        cfg.mode = RestreamMode::Passthrough;
        cfg.targetUrl = "udp://127.0.0.1:55000";
        cfg.username = "admin";
        cfg.password = "secret";
        cfg.serverMode = false;
        cfg.outputWidth = 1920;
        cfg.outputHeight = 1080;
        cfg.outputBitrate = 8000;
        cfg.srtLatencyMs = 40;

        RestreamManager::instance()->addChannel(cfg);

        auto channels = RestreamManager::instance()->channelIds();
        QVERIFY(channels.contains("test-001"));

        auto entry = RestreamManager::instance()->getChannel("test-001");
        QCOMPARE(entry["id"].toString(), QString("test-001"));
        QCOMPARE(entry["enabled"].toBool(), true);
        QCOMPARE(entry["protocol"].toInt(), static_cast<int>(RestreamProtocol::UDP));
        QCOMPARE(entry["username"].toString(), QString("admin"));
        QCOMPARE(entry["password"].toString(), QString("secret"));
        QCOMPARE(entry["serverMode"].toBool(), false);
        QCOMPARE(entry["outputBitrate"].toInt(), 8000);

        RestreamManager::instance()->removeChannel("test-001");
        channels = RestreamManager::instance()->channelIds();
        QVERIFY(!channels.contains("test-001"));
    }

    void testManagerSingleton()
    {
        auto* m1 = RestreamManager::instance();
        auto* m2 = RestreamManager::instance();
        QCOMPARE(m1, m2);
    }

    void testFactoryRegistration()
    {
        RestreamChannelConfig cfg;
        cfg.id = "factory-test";
        cfg.targetUrl = "udp://127.0.0.1:65530";

        RestreamManager::instance()->addChannel(cfg);
        bool ok = RestreamManager::instance()->startChannel("factory-test");
        QVERIFY(ok);

        QVERIFY(RestreamManager::instance()->anyActive());

        RestreamManager::instance()->stopChannel("factory-test");
        QVERIFY(!RestreamManager::instance()->anyActive());
        RestreamManager::instance()->removeChannel("factory-test");
    }

    void testUdpPassthrough()
    {
#ifdef Q_OS_WIN32
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        SOCKET recvSocket = socket(AF_INET, SOCK_DGRAM, 0);
        QVERIFY(recvSocket != INVALID_SOCKET);
#else
        int recvSocket = socket(AF_INET, SOCK_DGRAM, 0);
        QVERIFY(recvSocket >= 0);
#endif

        struct sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(65000);

#ifdef Q_OS_WIN32
        bind(recvSocket, (struct sockaddr*)&addr, sizeof(addr));
        u_long mode = 1;
        ioctlsocket(recvSocket, FIONBIO, &mode);
#else
        bind(recvSocket, (struct sockaddr*)&addr, sizeof(addr));
        fcntl(recvSocket, F_SETFL, O_NONBLOCK);
#endif

        RestreamChannelConfig cfg;
        cfg.id = "udp-test";
        cfg.protocol = RestreamProtocol::UDP;
        cfg.targetUrl = "udp://127.0.0.1:65000";
        RestreamManager::instance()->addChannel(cfg);
        bool ok = RestreamManager::instance()->startChannel("udp-test");
        QVERIFY(ok);

        QThread::msleep(200);

        RestreamManager::instance()->onEncodedDataReady(
            k_TestNalu, sizeof(k_TestNalu),
            true, 0,
            1, 1920, 1080, 60);

        QThread::msleep(500);

        char recvBuf[4096];
        int got = 0;
        for (int retry = 0; retry < 20; retry++) {
#ifdef Q_OS_WIN32
            got = recv(recvSocket, recvBuf, sizeof(recvBuf), 0);
            if (got == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK)
#else
            got = recv(recvSocket, recvBuf, sizeof(recvBuf), 0);
            if (got < 0 && errno == EAGAIN)
#endif
            {
                QThread::msleep(100);
                continue;
            }
            break;
        }

        QVERIFY2(got > 0, "Should have received UDP data");
        QCOMPARE(got, (int)sizeof(k_TestNalu));
        QCOMPARE(memcmp(recvBuf, k_TestNalu, sizeof(k_TestNalu)), 0);

        RestreamManager::instance()->stopChannel("udp-test");
        RestreamManager::instance()->removeChannel("udp-test");
#ifdef Q_OS_WIN32
        closesocket(recvSocket);
        WSACleanup();
#else
        close(recvSocket);
#endif
    }

    void testTcpServerMode()
    {
        QSKIP("TCP server mode requires proper thread-event-loop integration (TODO)");
    }

    void testTcpClientMode()
    {
        QSKIP("TCP client mode requires proper thread-event-loop integration (TODO)");
    }

    void testMultiChannel()
    {
        struct sockaddr_in addr1, addr2;
        memset(&addr1, 0, sizeof(addr1));
        addr1.sin_family = AF_INET;
        addr1.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr1.sin_port = htons(65010);
        memset(&addr2, 0, sizeof(addr2));
        addr2.sin_family = AF_INET;
        addr2.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr2.sin_port = htons(65011);

#ifdef Q_OS_WIN32
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        SOCKET s1 = socket(AF_INET, SOCK_DGRAM, 0);
        SOCKET s2 = socket(AF_INET, SOCK_DGRAM, 0);
        bind(s1, (struct sockaddr*)&addr1, sizeof(addr1));
        bind(s2, (struct sockaddr*)&addr2, sizeof(addr2));
        u_long mode = 1;
        ioctlsocket(s1, FIONBIO, &mode);
        ioctlsocket(s2, FIONBIO, &mode);
#else
        int s1 = socket(AF_INET, SOCK_DGRAM, 0);
        int s2 = socket(AF_INET, SOCK_DGRAM, 0);
        bind(s1, (struct sockaddr*)&addr1, sizeof(addr1));
        bind(s2, (struct sockaddr*)&addr2, sizeof(addr2));
        fcntl(s1, F_SETFL, O_NONBLOCK);
        fcntl(s2, F_SETFL, O_NONBLOCK);
#endif

        RestreamChannelConfig cfg1;
        cfg1.id = "multi-1";
        cfg1.protocol = RestreamProtocol::UDP;
        cfg1.targetUrl = "udp://127.0.0.1:65010";
        RestreamManager::instance()->addChannel(cfg1);

        RestreamChannelConfig cfg2;
        cfg2.id = "multi-2";
        cfg2.protocol = RestreamProtocol::UDP;
        cfg2.targetUrl = "udp://127.0.0.1:65011";
        RestreamManager::instance()->addChannel(cfg2);

        QVERIFY(RestreamManager::instance()->startChannel("multi-1"));
        QVERIFY(RestreamManager::instance()->startChannel("multi-2"));
        QCOMPARE(RestreamManager::instance()->channelIds().size(), 2);

        QThread::msleep(200);

        RestreamManager::instance()->onEncodedDataReady(
            k_TestNalu, sizeof(k_TestNalu),
            true, 0,
            1, 1920, 1080, 60);
        QThread::msleep(500);

        char buf1[4096], buf2[4096];
        int got1 = 0, got2 = 0;
        for (int i = 0; i < 20; i++) {
#ifdef Q_OS_WIN32
            got1 = recv(s1, buf1, sizeof(buf1), 0);
            if (got1 == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) got1 = 0;
            got2 = recv(s2, buf2, sizeof(buf2), 0);
            if (got2 == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) got2 = 0;
#else
            got1 = recv(s1, buf1, sizeof(buf1), 0);
            if (got1 < 0 && errno == EAGAIN) got1 = 0;
            got2 = recv(s2, buf2, sizeof(buf2), 0);
            if (got2 < 0 && errno == EAGAIN) got2 = 0;
#endif
            if (got1 > 0 && got2 > 0) break;
            QThread::msleep(100);
        }

        QVERIFY2(got1 > 0, "Channel 1 should have received data");
        QVERIFY2(got2 > 0, "Channel 2 should have received data");

        RestreamManager::instance()->stopAll();
        QVERIFY(!RestreamManager::instance()->anyActive());

        RestreamManager::instance()->removeChannel("multi-1");
        RestreamManager::instance()->removeChannel("multi-2");
#ifdef Q_OS_WIN32
        closesocket(s1);
        closesocket(s2);
        WSACleanup();
#else
        close(s1);
        close(s2);
#endif
    }

    void testPassthroughVsTranscodeConfig()
    {
        RestreamChannelConfig passthrough;
        passthrough.id = "mode-pt";
        passthrough.mode = RestreamMode::Passthrough;
        RestreamManager::instance()->addChannel(passthrough);

        auto entry = RestreamManager::instance()->getChannel("mode-pt");
        QCOMPARE(entry["mode"].toInt(), static_cast<int>(RestreamMode::Passthrough));

        RestreamChannelConfig transcode;
        transcode.id = "mode-tc";
        transcode.mode = RestreamMode::Transcode;
        transcode.outputWidth = 1280;
        transcode.outputHeight = 720;
        transcode.outputBitrate = 4000;
        RestreamManager::instance()->addChannel(transcode);

        entry = RestreamManager::instance()->getChannel("mode-tc");
        QCOMPARE(entry["mode"].toInt(), static_cast<int>(RestreamMode::Transcode));
        QCOMPARE(entry["outputWidth"].toInt(), 1280);
        QCOMPARE(entry["outputBitrate"].toInt(), 4000);

        RestreamManager::instance()->removeChannel("mode-pt");
        RestreamManager::instance()->removeChannel("mode-tc");
    }

    void testAuthConfigPersistence()
    {
        RestreamChannelConfig cfg;
        cfg.id = "auth-test";
        cfg.protocol = RestreamProtocol::RTSP;
        cfg.targetUrl = "rtsp://192.168.1.1:554/stream";
        cfg.username = "admin";
        cfg.password = "pass123";

        RestreamManager::instance()->addChannel(cfg);
        RestreamManager::instance()->saveConfigToPreferences();

        RestreamManager::instance()->loadConfigFromPreferences();

        auto entry = RestreamManager::instance()->getChannel("auth-test");
        QCOMPARE(entry["username"].toString(), QString("admin"));
        QCOMPARE(entry["password"].toString(), QString("pass123"));
        QCOMPARE(entry["targetUrl"].toString(), QString("rtsp://192.168.1.1:554/stream"));

        RestreamManager::instance()->removeChannel("auth-test");
    }
};

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("Moonlight Game Streaming Project");
    QCoreApplication::setOrganizationDomain("moonlight-stream.com");
    QCoreApplication::setApplicationName("Moonlight");

    RestreamManager::instance()->registerFactory(RestreamProtocol::UDP,
        []() -> IRestreamer* { return new FfmpegRestreamer(); });
    RestreamManager::instance()->registerFactory(RestreamProtocol::TCP,
        []() -> IRestreamer* { return new FfmpegRestreamer(); });
    RestreamManager::instance()->registerFactory(RestreamProtocol::SRT,
        []() -> IRestreamer* { return new FfmpegRestreamer(); });
    RestreamManager::instance()->registerFactory(RestreamProtocol::RTMP,
        []() -> IRestreamer* { return new FfmpegRestreamer(); });
    RestreamManager::instance()->registerFactory(RestreamProtocol::RTSP,
        []() -> IRestreamer* { return new FfmpegRestreamer(); });

    RestreamTest test;
    int ret = QTest::qExec(&test, argc, argv);

    QSettings settings;
    settings.remove("restreamChannels");

    return ret;
}

#include "test_restream.moc"
