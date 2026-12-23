#pragma once

// Loopback half of the external PKCE login flow. The browser never gets
// embedded into OBS: Streamlabs redirects the user's default browser to a
// random 127.0.0.1 port owned by this short-lived server, which only
// accepts the one authorization callback and then closes.
//
// The authorization code is a secret. It is emitted exactly once for the
// auth manager and is never logged here.

#include <QObject>
#include <QString>
#include <QTcpServer>

#include <memory>

class QTcpSocket;

namespace TikTokLoopbackAuth {

enum class CallbackType {
    Other,
    Success,
    Failure,
};

struct Callback {
    CallbackType type = CallbackType::Other;
    QString code; // SECRET, populated only for Success
};

// Parses one HTTP request head. Only an explicit Streamlabs `success`
// query item can complete the flow; unrelated local requests receive the
// generic response and never complete it.
Callback ParseHttpRequest(const QByteArray &requestHead);

// Secret-free HTTP responses. Success follows Streamlabs Desktop's
// redirect target so the user lands on the official completion page.
QByteArray BuildHttpResponse(bool success);

} // namespace TikTokLoopbackAuth

class TikTokLoopbackAuthServer : public QObject {
    Q_OBJECT

public:
    explicit TikTokLoopbackAuthServer(QObject *parent = nullptr);
    ~TikTokLoopbackAuthServer() override;

    bool start();
    void stop();
    quint16 port() const;

signals:
    void callbackReceived(bool success, QString code);
    void failed(QString error);

private:
    void handleSocket(QTcpSocket *socket);
    void finish(bool success, const QString &code);

    QTcpServer server_;
    bool completed_ = false;
};
