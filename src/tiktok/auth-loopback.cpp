#include "tiktok/auth-loopback.h"

#include <QByteArray>
#include <QHostAddress>
#include <QTcpSocket>
#include <QUrlQuery>

namespace {

constexpr qsizetype kMaxRequestHeadBytes = 16 * 1024;

QString QueryValue(const QUrlQuery &query, const QString &key)
{
    return query.queryItemValue(key, QUrl::FullyDecoded);
}

} // namespace

namespace TikTokLoopbackAuth {

Callback ParseHttpRequest(const QByteArray &requestHead)
{
    Callback result;
    const int firstLineEnd = requestHead.indexOf('\n');
    if (firstLineEnd <= 0)
        return result;
    QByteArray firstLine = requestHead.left(firstLineEnd).trimmed();
    const QList<QByteArray> parts = firstLine.split(' ');
    if (parts.size() < 2 || parts.at(0) != "GET")
        return result;

    const QByteArray target = parts.at(1);
    const int queryStart = target.indexOf('?');
    if (queryStart < 0)
        return result;

    const QUrlQuery query(QString::fromUtf8(target.mid(queryStart + 1)));
    if (!query.hasQueryItem(QStringLiteral("success")))
        return result;

    const QString success = QueryValue(query, QStringLiteral("success")).toLower();
    if (success.isEmpty())
        return result;
    const QString reason = QueryValue(query, QStringLiteral("reason")).toLower();
    const QString code = QueryValue(query, QStringLiteral("code"));
    const bool explicitFailure =
        success == QStringLiteral("false") || reason == QStringLiteral("connected_with_another_account") ||
        reason == QStringLiteral("unknown");
    if (explicitFailure || code.isEmpty()) {
        result.type = CallbackType::Failure;
        return result;
    }

    result.type = CallbackType::Success;
    result.code = code;
    return result;
}

QByteArray BuildHttpResponse(bool success)
{
    const QByteArray location =
        success ? "https://streamlabs.com/streamlabs-obs/login-success"
                : "https://streamlabs.com/dashboard#/settings/account-settings/platforms";
    QByteArray response;
    response += "HTTP/1.1 302 Found\r\n";
    response += "Location: " + location + "\r\n";
    response += "Cache-Control: no-store\r\n";
    response += "Content-Length: 0\r\n";
    response += "Connection: close\r\n\r\n";
    return response;
}

} // namespace TikTokLoopbackAuth

TikTokLoopbackAuthServer::TikTokLoopbackAuthServer(QObject *parent) : QObject(parent) {}

TikTokLoopbackAuthServer::~TikTokLoopbackAuthServer()
{
    stop();
}

bool TikTokLoopbackAuthServer::start()
{
    if (server_.isListening())
        return true;
    if (!server_.listen(QHostAddress::LocalHost, 0))
        return false;
    connect(&server_, &QTcpServer::newConnection, this, [this]() {
        while (QTcpSocket *socket = server_.nextPendingConnection())
            handleSocket(socket);
    });
    return true;
}

void TikTokLoopbackAuthServer::stop()
{
    server_.close();
}

quint16 TikTokLoopbackAuthServer::port() const
{
    return server_.isListening() ? server_.serverPort() : 0;
}

void TikTokLoopbackAuthServer::handleSocket(QTcpSocket *socket)
{
    socket->setParent(this);
    auto buffer = std::make_shared<QByteArray>();
    connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer]() {
        if (completed_) {
            socket->disconnectFromHost();
            return;
        }
        buffer->append(socket->readAll());
        if (buffer->size() > kMaxRequestHeadBytes) {
            socket->disconnectFromHost();
            return;
        }
        const int headEnd = buffer->indexOf("\r\n\r\n");
        if (headEnd < 0)
            return;

        const TikTokLoopbackAuth::Callback callback =
            TikTokLoopbackAuth::ParseHttpRequest(buffer->left(headEnd));
        if (callback.type == TikTokLoopbackAuth::CallbackType::Other) {
            static const QByteArray generic =
                "HTTP/1.1 200 OK\r\nCache-Control: no-store\r\nContent-Type: text/plain\r\n"
                "Content-Length: 7\r\nConnection: close\r\n\r\nSuccess";
            socket->write(generic);
            socket->flush();
            socket->disconnectFromHost();
            return;
        }

        const bool success = callback.type == TikTokLoopbackAuth::CallbackType::Success;
        socket->write(TikTokLoopbackAuth::BuildHttpResponse(success));
        socket->flush();
        socket->disconnectFromHost();
        finish(success, success ? callback.code : QString());
    });
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
}

void TikTokLoopbackAuthServer::finish(bool success, const QString &code)
{
    if (completed_)
        return;
    completed_ = true;
    stop();
    emit callbackReceived(success, code);
}
