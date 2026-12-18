#include "syncserver.h"

#include "datafolder.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>

SyncServer::SyncServer(const QString &storePath, QObject *parent, int port)
    : QObject(parent), m_storePath(storePath), m_port(port) {
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(kMinutes * 60 * 1000);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        stop();
        setStatus("timedOut");
    });
}

SyncServer::~SyncServer() { stop(); }

bool SyncServer::running() const { return m_server && m_server->isListening(); }

QString SyncServer::folder() const { return QFileInfo(m_storePath).absolutePath(); }

QStringList SyncServer::addresses() const {
    QStringList out;
    for (const QHostAddress &a : QNetworkInterface::allAddresses())
        if (a.protocol() == QAbstractSocket::IPv4Protocol && !a.isLoopback() && !a.isLinkLocal())
            out << a.toString();
    return out;
}

void SyncServer::setStatus(const QString &status) {
    m_status = status;
    emit changed();
}

bool SyncServer::start() {
    if (running())
        return true;
    m_server = new QTcpServer(this);
    if (!m_server->listen(QHostAddress::AnyIPv4, m_port)) {
        delete m_server;
        m_server = nullptr;
        setStatus("portBusy");
        return false;
    }
    connect(m_server, &QTcpServer::newConnection, this, &SyncServer::onConnection);
    if (m_code.isEmpty() || m_code.size() != 6)
        m_code = QString::number(QRandomGenerator::system()->bounded(100000, 1000000));
    m_wrong = 0;
    m_timeout.start();
    setStatus("waiting");
    return true;
}

void SyncServer::stop() {
    m_timeout.stop();
    if (m_server) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
    m_buffers.clear();
    m_code.clear();
    emit changed();
}

bool SyncServer::allowedPath(const QString &path) {
    static const QRegularExpression picture("^pictures/[a-z0-9-]{1,40}-(portrait|full|token)-\\d{1,16}\\.(jpg|png|webp)$");
    static const QRegularExpression sheet("^[^/\\\\\\x00-\\x1f]{1,120}\\.pdf$", QRegularExpression::CaseInsensitiveOption);
    if (path.contains("..") || path.startsWith('.') || path.startsWith('-'))
        return false;
    return picture.match(path).hasMatch() || sheet.match(path).hasMatch();
}

QByteArray SyncServer::storeHash() const {
    QFile f(m_storePath);
    if (!f.open(QIODevice::ReadOnly))
        return "none";
    return QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex();
}

QStringList SyncServer::have() const {
    QStringList out;
    const QDir dir(folder());
    for (const QString &name : dir.entryList({"*.pdf", "*.PDF"}, QDir::Files))
        if (allowedPath(name))
            out << name;
    const QDir pictures(folder() + "/pictures");
    for (const QString &name : pictures.entryList(QDir::Files))
        if (allowedPath("pictures/" + name))
            out << "pictures/" + name;
    return out;
}

void SyncServer::onConnection() {
    while (m_server && m_server->hasPendingConnections()) {
        QTcpSocket *socket = m_server->nextPendingConnection();
        // Ours, so stopping the server never cuts off a reply being sent.
        socket->setParent(this);
        m_buffers.insert(socket, {});
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { onReadable(socket); });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            m_buffers.remove(socket);
            socket->deleteLater();
        });
    }
}

// One request per connection: the headers, then Content-Length bytes.
void SyncServer::onReadable(QTcpSocket *socket) {
    if (!m_buffers.contains(socket))
        return;
    QByteArray &buffer = m_buffers[socket];
    buffer += socket->readAll();
    const int end = buffer.indexOf("\r\n\r\n");
    if (end < 0) {
        if (buffer.size() > 16 * 1024)
            respond(socket, 431, R"({"ok": false, "error": "headers"})");
        return;
    }
    const QList<QByteArray> lines = buffer.left(end).split('\n');
    const QList<QByteArray> request = lines.value(0).trimmed().split(' ');
    QHash<QByteArray, QByteArray> headers;
    for (int i = 1; i < lines.size(); ++i) {
        const int colon = lines[i].indexOf(':');
        if (colon > 0)
            headers.insert(lines[i].left(colon).trimmed().toLower(), lines[i].mid(colon + 1).trimmed());
    }
    bool ok = true;
    const qint64 length = headers.value("content-length", "0").toLongLong(&ok);
    if (!ok || length < 0 || length > kMaxBody) {
        respond(socket, 413, R"({"ok": false, "error": "too-big"})");
        return;
    }
    if (buffer.size() - end - 4 < length)
        return;
    const QByteArray body = buffer.mid(end + 4, length);
    m_buffers.remove(socket);
    if (request.size() < 2) {
        respond(socket, 400, R"({"ok": false, "error": "request"})");
        return;
    }
    handle(socket, request[0], QString::fromUtf8(request[1]), headers, body);
}

void SyncServer::respond(QTcpSocket *socket, int status, const QByteArray &body, const QByteArray &type) {
    m_buffers.remove(socket);
    QByteArray head = "HTTP/1.1 " + QByteArray::number(status) + " " + (status < 300 ? "OK" : "Error") + "\r\n";
    head += "Content-Type: " + type + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n";
    socket->write(head + body);
    socket->disconnectFromHost();
}

void SyncServer::handle(QTcpSocket *socket, const QByteArray &method, const QString &target,
                        const QHash<QByteArray, QByteArray> &headers, const QByteArray &body) {
    // Everything needs the code; a few wrong ones and it stops listening.
    if (headers.value("x-omasheet-code") != m_code.toLatin1() || m_code.isEmpty()) {
        respond(socket, 403, R"({"ok": false, "error": "code"})");
        if (++m_wrong >= kMaxTries) {
            stop();
            setStatus("tooManyTries");
        }
        return;
    }
    m_timeout.start();
    const QUrl url(target);
    const QUrlQuery query(url.query());
    const QString route = url.path();

    if (route == "/omasheet/store" && method == "GET") {
        QFile f(m_storePath);
        const QByteArray store = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        const QJsonObject out{{"ok", true}, {"store", QString::fromUtf8(store)}, {"hash", QString::fromLatin1(storeHash())},
                              {"have", QJsonArray::fromStringList(have())}};
        setStatus("syncing");
        respond(socket, 200, QJsonDocument(out).toJson(QJsonDocument::Compact));
        return;
    }
    if (route == "/omasheet/store" && method == "PUT") {
        if (query.queryItemValue("base").toLatin1() != storeHash()) {
            respond(socket, 409, R"({"ok": false, "error": "changed"})");
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(body);
        if (!doc.isObject() || !doc.object().value("characters").isArray()) {
            respond(socket, 400, R"({"ok": false, "error": "not-a-list"})");
            return;
        }
        QString error;
        DataFolder::backUp(folder(), "phoneSync", true, &error);
        QSaveFile out(m_storePath);
        if (!out.open(QIODevice::WriteOnly) || out.write(body) != body.size() || !out.commit()) {
            respond(socket, 500, R"({"ok": false, "error": "write"})");
            return;
        }
        emit storeReplaced();
        respond(socket, 200, QJsonDocument(QJsonObject{{"ok", true}, {"hash", QString::fromLatin1(storeHash())}})
                                 .toJson(QJsonDocument::Compact));
        return;
    }
    if (route == "/omasheet/file") {
        const QString path = query.queryItemValue("path", QUrl::FullyDecoded);
        if (!allowedPath(path)) {
            respond(socket, 400, R"({"ok": false, "error": "path"})");
            return;
        }
        const QString full = folder() + "/" + path;
        if (method == "GET") {
            QFile f(full);
            if (QFileInfo(full).isSymLink() || !f.open(QIODevice::ReadOnly) || f.size() > kMaxBody) {
                respond(socket, 404, R"({"ok": false, "error": "missing"})");
                return;
            }
            respond(socket, 200, f.readAll(), "application/octet-stream");
            return;
        }
        if (method == "PUT") {
            if (QFileInfo::exists(full) || QFileInfo(full).isSymLink()) {
                respond(socket, 409, R"({"ok": false, "error": "exists"})");
                return;
            }
            QDir().mkpath(QFileInfo(full).absolutePath());
            QSaveFile out(full);
            if (!out.open(QIODevice::WriteOnly) || out.write(body) != body.size() || !out.commit()) {
                respond(socket, 500, R"({"ok": false, "error": "write"})");
                return;
            }
            respond(socket, 200, R"({"ok": true})");
            return;
        }
    }
    if (route == "/omasheet/done" && method == "POST") {
        m_lastSync = QDateTime::currentMSecsSinceEpoch();
        setStatus("synced");
        respond(socket, 200, R"({"ok": true})");
        return;
    }
    respond(socket, 404, R"({"ok": false, "error": "route"})");
}
