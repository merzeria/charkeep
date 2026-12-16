#include "sessionlog.h"

#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>

namespace {

constexpr int kMaxEntries = 5000;
constexpr qint64 kSessionGap = 8LL * 60 * 60 * 1000;

QString cleanText(const QString &text, int limit) {
    static const QRegularExpression control("[\\x00-\\x09\\x0b-\\x1f\\x7f]+");
    return QString(text).replace(control, " ").trimmed().left(limit);
}

// What the log keeps of a character, to compare with next time.
QJsonObject snapshot(const QVariantMap &c) {
    const QVariantMap hp = c.value("hp").toMap();
    const QJsonObject table = QJsonObject::fromVariantMap(c.value("extras").toMap().value("table").toMap());
    QJsonArray conditions;
    for (const QJsonValue &v : table.value("conditions").toArray())
        if (v.isString())
            conditions.append(v);
    return {{"hp", QJsonObject{{"current", hp.value("current").toInt()}, {"max", hp.value("max").toInt()}, {"temp", hp.value("temp").toInt()}}},
            {"xp", c.value("xp").toInt()},
            {"milestone", c.value("milestone").toBool()},
            {"level", c.value("sheetLevel").toInt()},
            {"conditions", conditions},
            {"exhaustion", table.value("exhaustion").toInt()}};
}

} // namespace

SessionLog::SessionLog(const QString &path, QObject *parent) : QObject(parent), m_path(path) { load(); }

qint64 SessionLog::now() const { return m_now > 0 ? m_now : QDateTime::currentMSecsSinceEpoch(); }

void SessionLog::load() {
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 8 * 1024 * 1024)
        return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    m_seen = root.value("seen").toObject();
    m_titles = root.value("titles").toObject();
    m_entries = {};
    for (const QJsonValue &v : root.value("entries").toArray()) {
        const QJsonObject e = v.toObject();
        if (e.value("n").toInt() <= 0 || e.value("t").toDouble() <= 0 || e.value("kind").toString().isEmpty())
            continue;
        m_entries.append(e);
        m_next = std::max(m_next, e.value("n").toInt() + 1);
    }
}

void SessionLog::save() {
    QSaveFile out(m_path);
    out.setDirectWriteFallback(false);
    const QJsonObject root{{"version", 1}, {"seen", m_seen}, {"titles", m_titles}, {"entries", m_entries}};
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        out.commit();
    }
    emit changed();
}

void SessionLog::add(QVariantMap entry) {
    m_removed = {};
    entry["n"] = m_next++;
    entry["t"] = double(now());
    m_entries.append(QJsonObject::fromVariantMap(entry));
    while (m_entries.size() > kMaxEntries)
        m_entries.removeFirst();
    save();
}

void SessionLog::observe(const QVariantList &characters) {
    QJsonObject seen;
    QList<QVariantMap> found;
    for (const QVariant &v : characters) {
        const QVariantMap c = v.toMap();
        const QString id = c.value("id").toString();
        const QJsonObject now = snapshot(c);
        seen[id] = now;
        if (!m_seen.contains(id))
            continue;     // first seen: nothing to compare with
        const QJsonObject before = m_seen.value(id).toObject();
        const bool hushed = m_hushed.contains(id);
        m_hushed.remove(id);
        auto entry = [&](const QString &kind, QVariantMap fields) {
            fields["kind"] = kind;
            fields["id"] = id;
            fields["name"] = c.value("name").toString();
            found << fields;
        };

        const int level = now.value("level").toInt(), levelBefore = before.value("level").toInt();
        if (level > levelBefore && levelBefore > 0)
            entry("level", {{"level", level}, {"className", c.value("className").toString()}});
        if (!now.value("milestone").toBool() && !before.value("milestone").toBool()) {
            const int xp = now.value("xp").toInt() - before.value("xp").toInt();
            if (xp != 0)
                entry("xp", {{"amount", xp}, {"total", now.value("xp").toInt()}});
        }

        if (!hushed) {
            const QJsonObject hp = now.value("hp").toObject(), was = before.value("hp").toObject();
            const int max = hp.value("max").toInt(), current = hp.value("current").toInt(), temp = hp.value("temp").toInt();
            if (max != was.value("max").toInt()) {
                // A level-up's new maximum is said by the level.
                if (level == levelBefore && max > 0)
                    entry("maxHp", {{"max", max}});
            } else if (max > 0) {
                const int tempGained = temp - was.value("temp").toInt();
                if (tempGained > 0)
                    entry("temp", {{"amount", tempGained}});
                // Damage counts what temporary hit points took too.
                const int change = (current + std::min(temp, was.value("temp").toInt()))
                                   - (was.value("current").toInt() + was.value("temp").toInt());
                const int lost = tempGained > 0 ? was.value("current").toInt() - current : -change;
                if (lost > 0)
                    entry("damage", {{"amount", lost}, {"current", current}, {"max", max}});
                else if (current > was.value("current").toInt())
                    entry("heal", {{"amount", current - was.value("current").toInt()}, {"current", current}, {"max", max}});
            }
            QStringList had, has;
            for (const QJsonValue &x : before.value("conditions").toArray())
                had << x.toString();
            for (const QJsonValue &x : now.value("conditions").toArray())
                has << x.toString();
            for (const QString &name : has)
                if (!had.contains(name))
                    entry("condition", {{"condition", name}, {"on", true}});
            for (const QString &name : had)
                if (!has.contains(name))
                    entry("condition", {{"condition", name}, {"on", false}});
            if (now.value("exhaustion").toInt() != before.value("exhaustion").toInt())
                entry("exhaustion", {{"level", now.value("exhaustion").toInt()}});
        }
    }
    const bool same = seen == m_seen;
    m_seen = seen;
    if (found.isEmpty()) {
        if (!same)
            save();
        return;
    }
    for (QVariantMap &e : found) {
        e["n"] = m_next++;
        e["t"] = double(now());
        m_entries.append(QJsonObject::fromVariantMap(e));
    }
    while (m_entries.size() > kMaxEntries)
        m_entries.removeFirst();
    save();
}

bool SessionLog::note(const QString &text) {
    m_removed = {};
    const QString clean = cleanText(text, 2000);
    if (clean.isEmpty())
        return false;
    add({{"kind", "note"}, {"text", clean}});
    return true;
}

void SessionLog::startSession() {
    add({{"kind", "start"}});
}

void SessionLog::setTitle(const QString &start, const QString &title) {
    static const QRegularExpression number("^\\d{1,16}$");
    if (!number.match(start).hasMatch())
        return;
    const QString clean = cleanText(title, 80).simplified();
    if (clean.isEmpty())
        m_titles.remove(start);
    else
        m_titles[start] = clean;
    save();
}

void SessionLog::remove(int n) {
    for (int i = 0; i < m_entries.size(); ++i)
        if (m_entries.at(i).toObject().value("n").toInt() == n) {
            m_removed = m_entries.at(i).toObject();
            m_entries.removeAt(i);
            save();
            return;
        }
}

void SessionLog::restore() {
    if (m_removed.isEmpty())
        return;
    // Back where it was, by its number.
    const int n = m_removed.value("n").toInt();
    int at = 0;
    while (at < m_entries.size() && m_entries.at(at).toObject().value("n").toInt() < n)
        ++at;
    m_entries.insert(at, m_removed);
    m_removed = {};
    save();
}

QVariantList SessionLog::sessions() const {
    QList<QVariantMap> out;
    qint64 last = 0;
    for (const QJsonValue &v : m_entries) {
        const QJsonObject e = v.toObject();
        const qint64 t = qint64(e.value("t").toDouble());
        if (out.isEmpty() || e.value("kind").toString() == "start" || t - last >= kSessionGap) {
            const QString start = QString::number(t);
            out << QVariantMap{{"start", start}, {"number", int(out.size()) + 1},
                               {"title", m_titles.value(start).toString()}, {"entries", QVariantList()}};
        }
        last = t;
        if (e.value("kind").toString() == "start")
            continue;
        QVariantList entries = out.last().value("entries").toList();
        entries << e.toVariantMap();
        out.last()["entries"] = entries;
    }
    QVariantList newestFirst;
    for (auto it = out.crbegin(); it != out.crend(); ++it)
        newestFirst << *it;
    return newestFirst;
}
