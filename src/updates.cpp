#include "updates.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSettings>

namespace {
constexpr qint64 kDay = 24LL * 60 * 60 * 1000;
constexpr qint64 kMaxReply = 512 * 1024;
const QString kReleases = QStringLiteral("https://github.com/merzeria/omasheet/releases/");
const QRegularExpression kVersion(QStringLiteral("^v?(\\d{1,4})\\.(\\d{1,4})\\.(\\d{1,4})$"));
}

const QUrl Updates::kSource(QStringLiteral("https://api.github.com/repos/merzeria/omasheet/releases/latest"));

Updates::Updates(const QString &iniPath, const QString &current, const QUrl &source, QObject *parent)
    : QObject(parent), m_ini(iniPath), m_current(current), m_source(source) {
    QSettings s(m_ini, QSettings::IniFormat);
    m_enabled = s.value("updates/check", true).toBool();
    m_latest = s.value("updates/latest").toString();
    m_url = s.value("updates/url").toString();
    m_dismissed = s.value("updates/dismissed").toString();
    m_checkedAt = s.value("updates/checkedAt", 0).toLongLong();
    m_timer.setInterval(6 * 60 * 60 * 1000);
    connect(&m_timer, &QTimer::timeout, this, [this] { check(); });
}

qint64 Updates::now() const { return m_now ? m_now : QDateTime::currentMSecsSinceEpoch(); }

int Updates::compare(const QString &a, const QString &b) {
    const auto parts = [](const QString &v) {
        const QRegularExpressionMatch m = kVersion.match(v);
        return m.hasMatch() ? QList<int>{m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toInt()} : QList<int>{};
    };
    const QList<int> x = parts(a), y = parts(b);
    if (x.isEmpty() || y.isEmpty())
        return 0;
    return x < y ? -1 : x > y ? 1 : 0;
}

bool Updates::available() const {
    return m_enabled && !m_current.isEmpty() && compare(m_latest, m_current) > 0 && m_latest != m_dismissed
        && m_url.startsWith(kReleases);
}

void Updates::setEnabled(bool on) {
    if (on == m_enabled)
        return;
    m_enabled = on;
    QSettings(m_ini, QSettings::IniFormat).setValue("updates/check", on);
    emit changed();
    if (on)
        check();
}

void Updates::start() {
    check();
    m_timer.start();
}

void Updates::check(bool force) {
    if (!m_enabled || m_current.isEmpty() || m_busy)
        return;
    if (!force && m_checkedAt > 0 && now() - m_checkedAt < kDay && m_checkedAt <= now())
        return;
    if (!m_net)
        m_net = new QNetworkAccessManager(this);
    QNetworkRequest request(m_source);
    request.setRawHeader("Accept", "application/vnd.github+json");
    // GitHub's API wants a User-Agent: the app's name and version, nothing more.
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Omasheet/%1").arg(m_current));
    request.setTransferTimeout(15000);
    m_busy = true;
    QNetworkReply *reply = m_net->get(request);
    // A reply far bigger than a release's description is not one.
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
        if (got > kMaxReply)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        m_busy = false;
        const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        // Offline, or GitHub said no: quietly try again another time.
        if (reply->error() != QNetworkReply::NoError || (status.isValid() && status.toInt() != 200))
            return;
        arrived(reply->readAll());
    });
}

void Updates::arrived(const QByteArray &body) {
    if (body.size() > kMaxReply)
        return;
    const QJsonObject release = QJsonDocument::fromJson(body).object();
    const QString tag = release.value("tag_name").toString();
    const QString url = release.value("html_url").toString();
    if (release.value("draft").toBool() || release.value("prerelease").toBool() || !kVersion.match(tag).hasMatch()
        || !url.startsWith(kReleases) || url.size() > 200)
        return;
    m_latest = tag.startsWith('v') ? tag.mid(1) : tag;
    m_url = url;
    m_checkedAt = now();
    QSettings s(m_ini, QSettings::IniFormat);
    s.setValue("updates/latest", m_latest);
    s.setValue("updates/url", m_url);
    s.setValue("updates/checkedAt", m_checkedAt);
    emit changed();
}

void Updates::dismiss() {
    if (m_latest.isEmpty())
        return;
    m_dismissed = m_latest;
    QSettings(m_ini, QSettings::IniFormat).setValue("updates/dismissed", m_dismissed);
    emit changed();
}

void Updates::openDownload() {
    if (m_url.startsWith(kReleases))
        QDesktopServices::openUrl(QUrl(m_url));
}
