#pragma once

#include <QLocalServer>
#include <QObject>

// One window per character list. The bar plugin's button starts the app
// with a character's id; when a window is already open, the new start hands
// the id to it over a local socket and quits, rather than open a second
// window onto the same list.
class SingleInstance : public QObject {
    Q_OBJECT
public:
    explicit SingleInstance(const QString &storePath, QObject *parent = nullptr);

    // Gives the message to a window that's open: true when one took it.
    bool handOff(const QString &message);
    // Becomes the window others hand off to.
    bool listen();

    // The socket's name, from the list's path, so a test or a preview with
    // its own list never reaches the user's window.
    QString name() const { return m_name; }

signals:
    void messageReceived(const QString &message);

private:
    QString m_name;
    QLocalServer m_server;
};
