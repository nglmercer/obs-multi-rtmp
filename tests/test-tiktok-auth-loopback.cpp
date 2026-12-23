// Loopback PKCE callback parser plus a real localhost round trip. No
// external network or browser is involved.
#include <iostream>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QTcpSocket>

#include "tiktok/auth-loopback.h"

static int g_checks = 0;
#define CHECK(cond)                                                  \
    do {                                                             \
        ++g_checks;                                                  \
        if (!(cond)) {                                               \
            std::cerr << "FAIL " << __LINE__ << ": " #cond "\n";      \
            return 1;                                                \
        }                                                            \
    } while (0)

static int TestParser()
{
    using namespace TikTokLoopbackAuth;

    const Callback success =
        ParseHttpRequest("GET /callback?success=true&code=abc%20123 HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
    CHECK(success.type == CallbackType::Success);
    CHECK(success.code == QStringLiteral("abc 123"));

    const Callback failure =
        ParseHttpRequest("GET /?success=false&reason=unknown HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
    CHECK(failure.type == CallbackType::Failure);
    CHECK(failure.code.isEmpty());

    const Callback missingCode = ParseHttpRequest("GET /?success=true HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
    CHECK(missingCode.type == CallbackType::Failure);

    const Callback unrelated = ParseHttpRequest("GET /favicon.ico HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
    CHECK(unrelated.type == CallbackType::Other);

    CHECK(!BuildHttpResponse(true).contains("abc 123"));
    CHECK(BuildHttpResponse(true).contains("login-success"));
    CHECK(BuildHttpResponse(false).contains("account-settings"));
    return 0;
}

static int TestLocalhostRoundTrip(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    TikTokLoopbackAuthServer server;
    CHECK(server.start());
    CHECK(server.port() != 0);

    bool received = false;
    bool success = false;
    QString code;
    QObject::connect(&server, &TikTokLoopbackAuthServer::callbackReceived, &app,
             [&](bool gotSuccess, const QString &gotCode) {
                 received = true;
                 success = gotSuccess;
                 code = gotCode;
             });

    QTcpSocket client;
    client.connectToHost(QHostAddress::LocalHost, server.port());
    CHECK(client.waitForConnected(1000));
    client.write("GET /callback?success=true&code=roundtrip HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
    CHECK(client.flush());

    QElapsedTimer timer;
    timer.start();
    while (!received && timer.elapsed() < 2000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    CHECK(received);
    CHECK(success);
    CHECK(code == QStringLiteral("roundtrip"));
    return 0;
}

int main(int argc, char **argv)
{
    if (TestParser())
        return 1;
    if (TestLocalhostRoundTrip(argc, argv))
        return 1;
    std::cout << "all " << g_checks << " checks passed\n";
    return 0;
}
