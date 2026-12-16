#include "singleinstance.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QLocalSocket>
#include <QStandardPaths>

SingleInstance::SingleInstance(const QString &storePath, QObject *parent) : QObject(parent) {
    const QByteArray key = QCryptographicHash::hash(QFileInfo(storePath).absoluteFilePath().toUtf8(),
                                                    QCryptographicHash::Sha256).toHex().left(16);
    m_name = "omasheet-" + QString::fromLatin1(key);
#ifndef Q_OS_WIN
    // In the user's own runtime folder rather than /tmp, where anyone could
    // take the name first. (Windows' named pipes are per session already.)
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (!runtime.isEmpty())
        m_name = QDir(runtime).filePath(m_name + ".sock");
#endif
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&m_server, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *socket = m_server.nextPendingConnection()) {
            connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QLocalSocket::readyRead, this, [this, socket] {
                // One line: a character's id, or the path of a shared
                // character to add, so a few thousand bytes at most.
                while (socket->canReadLine())
                    emit messageReceived(QString::fromUtf8(socket->readLine(4096)).trimmed());
                if (socket->bytesAvailable() > 4096)
                    socket->abort();
            });
        }
    });
}

bool SingleInstance::handOff(const QString &message) {
    QLocalSocket socket;
    socket.connectToServer(m_name);
    if (!socket.waitForConnected(500))
        return false;
    socket.write(message.left(2000).toUtf8() + '\n');
    const bool sent = socket.waitForBytesWritten(500);
    socket.disconnectFromServer();
    if (socket.state() != QLocalSocket::UnconnectedState)
        socket.waitForDisconnected(500);
    return sent;
}

bool SingleInstance::listen() {
    if (m_server.listen(m_name))
        return true;
    // Left behind by a window that crashed: nothing answered handOff, so
    // nobody is using it.
    QLocalServer::removeServer(m_name);
    return m_server.listen(m_name);
}
