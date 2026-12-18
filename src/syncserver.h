#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>

class QTcpServer;
class QTcpSocket;

// Lets SailSheet, Omasheet on a Sailfish OS phone, sync with this computer
// over the home network. Runs only while the user has it open, for at most
// kMinutes, and answers only requests carrying the code it shows. The phone
// does the merging; this side only hands over and takes back the list and
// the files beside it:
//
//   GET  /omasheet/store            {store: "<characters.json>", hash, have: [files]}
//   PUT  /omasheet/store?base=HASH  the merged list, refused (409) if the list
//                                   changed since HASH; backed up first
//   GET  /omasheet/file?path=P      a sheet or picture
//   PUT  /omasheet/file?path=P      a new one (never over one that's there)
//   POST /omasheet/done             the phone is finished
class SyncServer : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString code READ code NOTIFY changed)
    Q_PROPERTY(int port READ port CONSTANT)
    Q_PROPERTY(QStringList addresses READ addresses NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(qint64 lastSync READ lastSync NOTIFY changed)

public:
    static constexpr int kPort = 52790;
    static constexpr int kMinutes = 10;
    static constexpr int kMaxTries = 5;
    static constexpr qint64 kMaxBody = 30 * 1024 * 1024;

    explicit SyncServer(const QString &storePath, QObject *parent = nullptr, int port = kPort);
    ~SyncServer() override;

    bool running() const;
    QString code() const { return m_code; }
    int port() const { return m_port; }
    QStringList addresses() const;
    QString status() const { return m_status; }
    qint64 lastSync() const { return m_lastSync; }

    Q_INVOKABLE bool start();
    Q_INVOKABLE void stop();

    // For tests: a known code.
    void setCode(const QString &code) { m_code = code; }

    // A path the phone may read or write: a sheet at the top of the folder,
    // or one of the app's pictures. Anything else is refused.
    static bool allowedPath(const QString &path);

signals:
    void changed();
    // The list was replaced by the phone's merge.
    void storeReplaced();

private:
    void onConnection();
    void onReadable(QTcpSocket *socket);
    void respond(QTcpSocket *socket, int status, const QByteArray &body,
                 const QByteArray &type = "application/json");
    void handle(QTcpSocket *socket, const QByteArray &method, const QString &target,
                const QHash<QByteArray, QByteArray> &headers, const QByteArray &body);
    QString folder() const;
    QByteArray storeHash() const;
    QStringList have() const;
    void setStatus(const QString &status);

    QString m_storePath;
    int m_port;
    QTcpServer *m_server = nullptr;
    QString m_code;
    QString m_status;
    qint64 m_lastSync = 0;
    int m_wrong = 0;
    QTimer m_timeout;
    QHash<QTcpSocket *, QByteArray> m_buffers;
};
