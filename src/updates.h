#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>

class QNetworkAccessManager;

// Whether a newer Character Keeper is out: at most once a day it asks GitHub for the
// latest release, and if that's newer than this one, says so until it's
// dismissed. It never downloads or installs anything; the notice links to
// the release page. Nothing about the user or their characters is sent.
class Updates : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    // This version, "1.8.0", or "" when the build doesn't know it (then it
    // never asks).
    Q_PROPERTY(QString current READ current CONSTANT)
    Q_PROPERTY(QString latest READ latest NOTIFY changed)
    // A newer version is out and hasn't been dismissed.
    Q_PROPERTY(bool available READ available NOTIFY changed)

public:
    static const QUrl kSource;

    Updates(const QString &iniPath, const QString &current, const QUrl &source = kSource, QObject *parent = nullptr);

    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    QString current() const { return m_current; }
    QString latest() const { return m_latest; }
    bool available() const;

    // Asks, unless it asked in the last day (or `force`).
    Q_INVOKABLE void check(bool force = false);
    // Asks now, and then every few hours while the app is open; each time
    // only if a day has passed.
    void start();
    // Not this version: quiet until a newer one.
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void openDownload();

    // -1, 0 or 1, comparing "1.10.0" and "1.9.2" as numbers; a version that
    // doesn't read as one is never newer.
    static int compare(const QString &a, const QString &b);

    // A release as GitHub describes it; check() hands its reply here.
    void arrived(const QByteArray &body);
    // For tests: the clock, and whether a request is out.
    void setNow(qint64 ms) { m_now = ms; }
    bool busy() const { return m_busy; }

signals:
    void changed();

private:
    qint64 now() const;

    QString m_ini;
    QString m_current;
    QUrl m_source;
    QNetworkAccessManager *m_net = nullptr;
    QTimer m_timer;
    bool m_enabled = true;
    bool m_busy = false;
    QString m_latest;
    QString m_url;
    QString m_dismissed;
    qint64 m_checkedAt = 0;
    qint64 m_now = 0;
};
