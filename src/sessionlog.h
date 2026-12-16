#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QVariant>

// What happened at the table, session by session: damage and healing, XP and
// levels, conditions, rests, spells cast, resources used and fights, written
// as they happen, with notes of the player's own. A character's numbers are
// compared with how the log last saw them, so what the bar plugin changes is
// written too, when the app next reads the list. Kept in session-log.json
// beside the character list:
//
//   {"version": 1,
//    "seen": {"gunnar": {"hp": {"current": 30, "max": 36, "temp": 0}, "xp": 900,
//                        "level": 3, "conditions": ["Prone"], "exhaustion": 0}},
//    "titles": {"1797427577302": "The smugglers' cove"},
//    "entries": [{"n": 1, "t": 1797427577302, "kind": "damage", "id": "gunnar",
//                 "name": "Gunnar", "amount": 7, "current": 29, "max": 36}]}
//
// A session is a run of entries with no gap of 8 hours or more, or one begun
// by hand ("start"); it's known by its first entry's time.
class SessionLog : public QObject {
    Q_OBJECT
    // Newest first: {start, number, title, entries: [...]}, entries oldest first.
    Q_PROPERTY(QVariantList sessions READ sessions NOTIFY changed)
    // A line removed that restore() can put back.
    Q_PROPERTY(bool canRestore READ canRestore NOTIFY changed)

public:
    explicit SessionLog(const QString &path, QObject *parent = nullptr);

    QVariantList sessions() const;

    // The characters as the store has them now: what changed since last time
    // is written down.
    void observe(const QVariantList &characters);
    // The next look at this character leaves out hit points, exhaustion and
    // conditions: a rest says what it did itself.
    void hush(const QString &id) { m_hushed.insert(id); }
    // An entry: kind and its fields; the time and number are added.
    void add(QVariantMap entry);

    Q_INVOKABLE bool note(const QString &text);
    Q_INVOKABLE void startSession();
    Q_INVOKABLE void setTitle(const QString &start, const QString &title);
    Q_INVOKABLE void remove(int n);
    Q_INVOKABLE void restore();
    bool canRestore() const { return !m_removed.isEmpty(); }

    // For tests: the clock.
    void setNow(qint64 ms) { m_now = ms; }

    // Reads the file again, after a backup was put back.
    void reload() {
        load();
        emit changed();
    }

signals:
    void changed();

private:
    void load();
    void save();
    qint64 now() const;

    QString m_path;
    QJsonObject m_seen;
    QJsonObject m_titles;
    QJsonArray m_entries;
    int m_next = 1;
    QSet<QString> m_hushed;
    QJsonObject m_removed;
    qint64 m_now = 0;
};
