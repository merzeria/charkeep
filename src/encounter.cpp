#include "encounter.h"

#include "backend.h"
#include "character.h"
#include "sessionlog.h"

#include <QFile>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>
#include <algorithm>

namespace {

constexpr int kMaxCombatants = 60;
constexpr int kNoInitiative = -1000;

QString cleanText(const QString &text, int limit) {
    static const QRegularExpression control("[\\x00-\\x1f\\x7f]+");
    return QString(text).replace(control, " ").simplified().left(limit);
}

QJsonObject tableOf(const QVariantMap &c) {
    return QJsonObject::fromVariantMap(c.value("extras").toMap().value("table").toMap());
}

// A number the app saved for the character, else the sheet's.
QVariant numberOf(const QVariantMap &c, const QString &key) {
    const QVariant app = c.value("extras").toMap().value("app").toMap().value(key);
    if (app.isValid() && !app.isNull())
        return app.toInt();
    const QVariant sheet = c.value("stats").toMap().value(key);
    if (sheet.isValid() && !sheet.isNull() && sheet.canConvert<int>())
        return sheet.toInt();
    return {};
}

QString knownCondition(const QString &name) {
    for (const QJsonValue &v : Character::rules().value("conditions").toArray()) {
        const QString known = v.toObject().value("name").toString();
        if (known.compare(name.trimmed(), Qt::CaseInsensitive) == 0)
            return known;
    }
    return {};
}

} // namespace

Encounter::Encounter(Backend *backend, const QString &path, QObject *parent)
    : QObject(parent), m_backend(backend), m_path(path),
      m_roll([](int sides) { return int(QRandomGenerator::global()->bounded(1, sides + 1)); }) {
    load();
    // The party's hit points and conditions are the characters' own.
    connect(m_backend, &Backend::charactersChanged, this, &Encounter::changed);
}

// ---------------------------------------------------------------- storage

void Encounter::load() {
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024)
        return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    m_list = {};
    QStringList keys;
    static const QRegularExpression keyPattern("^[pm]\\d{1,6}$");
    for (const QJsonValue &v : root.value("combatants").toArray()) {
        QJsonObject o = v.toObject();
        const QString key = o.value("key").toString();
        const QString kind = o.value("kind").toString();
        if (!keyPattern.match(key).hasMatch() || keys.contains(key) || (kind != "pc" && kind != "monster"))
            continue;
        if (kind == "pc" && o.value("id").toString().isEmpty())
            continue;
        if (kind == "monster" && cleanText(o.value("name").toString(), 60).isEmpty())
            continue;
        keys << key;
        m_list.append(o);
        if (m_list.size() >= kMaxCombatants)
            break;
    }
    m_round = std::clamp(root.value("round").toInt(), 0, 9999);
    m_turn = keys.contains(root.value("turn").toString()) ? root.value("turn").toString() : QString();
    m_next = std::max(root.value("next").toInt(1), 1);
    if (m_round == 0)
        m_turn.clear();
}

void Encounter::save() {
    QSaveFile out(m_path);
    out.setDirectWriteFallback(false);
    const QJsonObject root{{"version", 1}, {"round", m_round}, {"turn", m_turn}, {"next", m_next},
                           {"combatants", m_list}};
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
        out.commit();
    }
}

void Encounter::commit() {
    save();
    emit changed();
}

// ---------------------------------------------------------------- rows

int Encounter::bonusOf(const QJsonObject &o) const {
    if (o.value("kind").toString() == "monster")
        return o.value("bonus").toInt();
    return numberOf(m_backend->characterWithId(o.value("id").toString()), "initiative").toInt();
}

QVariantMap Encounter::row(const QJsonObject &o) const {
    QVariantMap r{{"key", o.value("key").toString()}, {"kind", o.value("kind").toString()}};
    r["init"] = o.contains("init") ? QVariant(o.value("init").toInt()) : QVariant();
    r["bonus"] = bonusOf(o);
    if (o.value("kind").toString() == "pc") {
        const QVariantMap c = m_backend->characterWithId(o.value("id").toString());
        if (c.isEmpty())
            return {};
        const QJsonObject table = tableOf(c);
        r["id"] = c.value("id");
        r["name"] = c.value("name");
        r["line"] = m_backend->classLine(c);
        r["hp"] = c.value("hp");
        r["ac"] = numberOf(c, "ac");
        r["passive"] = numberOf(c, "passive");
        r["conditions"] = table.value("conditions").toArray().toVariantList();
        r["exhaustion"] = table.value("exhaustion").toInt();
        r["deathSaves"] = table.value("deathSaves").toObject().toVariantMap();
        r["token"] = c.value("pictures").toMap().value("token");
    } else {
        r["name"] = o.value("name").toString();
        r["line"] = o.value("type").toString();
        r["hp"] = o.value("hp").toObject().toVariantMap();
        r["ac"] = o.contains("ac") ? QVariant(o.value("ac").toInt()) : QVariant();
        r["conditions"] = o.value("conditions").toArray().toVariantList();
    }
    const QVariantMap hp = r.value("hp").toMap();
    r["down"] = hp.value("max").toInt() > 0 && hp.value("current").toInt() <= 0;
    r["current"] = !m_turn.isEmpty() && m_turn == r.value("key").toString();
    return r;
}

// Highest initiative first; a tie goes to the higher bonus, then to whoever
// joined first. Those without an initiative wait at the bottom.
QList<QVariantMap> Encounter::ordered() const {
    QList<QVariantMap> list;
    for (int i = 0; i < m_list.size(); ++i) {
        QVariantMap r = row(m_list.at(i).toObject());
        if (r.isEmpty())
            continue;
        r["order"] = i;
        list << r;
    }
    std::stable_sort(list.begin(), list.end(), [](const QVariantMap &a, const QVariantMap &b) {
        const int ia = a.value("init").isNull() ? kNoInitiative : a.value("init").toInt();
        const int ib = b.value("init").isNull() ? kNoInitiative : b.value("init").toInt();
        if (ia != ib)
            return ia > ib;
        return a.value("bonus").toInt() > b.value("bonus").toInt();
    });
    return list;
}

QVariantList Encounter::rows() const {
    QVariantList out;
    for (const QVariantMap &r : ordered())
        out << r;
    return out;
}

bool Encounter::hasMonsters() const {
    for (const QJsonValue &v : m_list)
        if (v.toObject().value("kind").toString() == "monster")
            return true;
    return false;
}

// ---------------------------------------------------------------- changes

void Encounter::addParty() {
    QStringList in;
    for (const QJsonValue &v : m_list)
        if (v.toObject().value("kind").toString() == "pc")
            in << v.toObject().value("id").toString();
    bool added = false;
    for (const QVariant &v : m_backend->characters()) {
        const QString id = v.toMap().value("id").toString();
        if (id.isEmpty() || in.contains(id) || m_list.size() >= kMaxCombatants)
            continue;
        m_list.append(QJsonObject{{"key", QStringLiteral("p%1").arg(m_next++)}, {"kind", "pc"}, {"id", id}});
        added = true;
    }
    if (added)
        commit();
}

int Encounter::rollHp(const QString &text, const std::function<int(int)> &roll) {
    static const QRegularExpression plain("^\\s*(\\d{1,5})\\s*$");
    static const QRegularExpression dice("^\\s*(\\d{1,2})\\s*d\\s*(\\d{1,3})\\s*(?:([+-])\\s*(\\d{1,4}))?\\s*$",
                                         QRegularExpression::CaseInsensitiveOption);
    if (const auto m = plain.match(text); m.hasMatch())
        return m.captured(1).toInt() > 0 ? m.captured(1).toInt() : -1;
    const auto m = dice.match(text);
    if (!m.hasMatch())
        return -1;
    const int count = m.captured(1).toInt(), sides = m.captured(2).toInt();
    if (count < 1 || sides < 2)
        return -1;
    int total = 0;
    for (int i = 0; i < count; ++i)
        total += std::clamp(roll(sides), 1, sides);
    if (!m.captured(3).isEmpty())
        total += (m.captured(3) == "-" ? -1 : 1) * m.captured(4).toInt();
    return std::max(1, total);
}

QString Encounter::addMonster(const QVariantMap &monster) {
    const QString name = cleanText(monster.value("name").toString(), 50);
    if (name.isEmpty())
        return "name";
    const int count = std::clamp(monster.value("count").toInt(), 1, 20);
    const QString hpText = monster.value("hp").toString().trimmed();
    if (rollHp(hpText, [](int sides) { return sides; }) < 0)
        return "hp";
    if (m_list.size() + count > kMaxCombatants)
        return "full";

    // Several of one kind are numbered, carrying on from those already here.
    static const QRegularExpression numbered("^(.*) (\\d{1,3})$");
    int highest = 0;
    bool plainTaken = false;
    for (const QJsonValue &v : m_list) {
        const QString other = v.toObject().value("name").toString();
        if (v.toObject().value("kind").toString() != "monster")
            continue;
        if (other == name)
            plainTaken = true;
        const auto m = numbered.match(other);
        if (m.hasMatch() && m.captured(1) == name)
            highest = std::max(highest, m.captured(2).toInt());
    }
    const bool number = count > 1 || plainTaken || highest > 0;
    if (plainTaken && highest == 0) {
        // The one already here becomes the first.
        for (int i = 0; i < m_list.size(); ++i) {
            QJsonObject o = m_list.at(i).toObject();
            if (o.value("kind").toString() == "monster" && o.value("name").toString() == name) {
                o["name"] = name + " 1";
                m_list[i] = o;
                highest = 1;
                break;
            }
        }
    }
    const int bonus = std::clamp(monster.value("init").toInt(), -10, 30);
    for (int i = 0; i < count; ++i) {
        const int hp = rollHp(hpText, m_roll);
        QJsonObject o{{"key", QStringLiteral("m%1").arg(m_next++)},
                      {"kind", "monster"},
                      {"name", number ? QStringLiteral("%1 %2").arg(name).arg(highest + i + 1) : name},
                      {"bonus", bonus},
                      {"hp", QJsonObject{{"max", hp}, {"current", hp}, {"temp", 0}}}};
        const QVariant ac = monster.value("ac");
        if (ac.isValid() && !ac.toString().trimmed().isEmpty())
            o["ac"] = std::clamp(ac.toInt(), 0, 50);
        const QString type = cleanText(monster.value("type").toString(), 30);
        if (!type.isEmpty())
            o["type"] = type;
        // Joining a fight under way: their initiative is rolled at once.
        if (m_round > 0)
            o["init"] = m_roll(20) + bonus;
        m_list.append(o);
    }
    commit();
    return {};
}

bool Encounter::setInitiative(const QString &key, const QString &text) {
    static const QRegularExpression number("^\\s*(-?\\d{1,2})\\s*$");
    const auto m = number.match(text);
    if (!text.trimmed().isEmpty() && !m.hasMatch())
        return false;
    for (int i = 0; i < m_list.size(); ++i) {
        QJsonObject o = m_list.at(i).toObject();
        if (o.value("key").toString() != key)
            continue;
        if (text.trimmed().isEmpty())
            o.remove("init");
        else
            o["init"] = std::clamp(m.captured(1).toInt(), -10, 60);
        m_list[i] = o;
        commit();
        return true;
    }
    return false;
}

void Encounter::rollInitiative() {
    bool rolled = false;
    for (int i = 0; i < m_list.size(); ++i) {
        QJsonObject o = m_list.at(i).toObject();
        if (o.contains("init"))
            continue;
        o["init"] = m_roll(20) + bonusOf(o);
        m_list[i] = o;
        rolled = true;
    }
    if (rolled)
        commit();
}

void Encounter::start() {
    if (m_list.isEmpty())
        return;
    rollInitiative();
    const QList<QVariantMap> list = ordered();
    if (list.isEmpty())
        return;
    m_round = 1;
    m_turn = list.first().value("key").toString();
    // Monsters already down don't take the first turn.
    if (list.first().value("down").toBool() && list.first().value("kind") == "monster") {
        m_turn.clear();
        m_round = 1;
        for (const QVariantMap &r : list)
            if (!(r.value("down").toBool() && r.value("kind") == "monster")) {
                m_turn = r.value("key").toString();
                break;
            }
        if (m_turn.isEmpty())
            m_turn = list.first().value("key").toString();
    }
    commit();
}

void Encounter::step(int by) {
    const QList<QVariantMap> list = ordered();
    if (list.isEmpty() || m_round == 0)
        return;
    int at = 0;
    for (int i = 0; i < list.size(); ++i)
        if (list.at(i).value("key").toString() == m_turn)
            at = i;
    for (int tries = 0; tries < list.size(); ++tries) {
        at += by;
        if (at >= list.size()) {
            at = 0;
            ++m_round;
        } else if (at < 0) {
            if (m_round <= 1) {
                at = 0;
                break;
            }
            at = list.size() - 1;
            --m_round;
        }
        // A monster at 0 hit points is out of the fight; a character at 0
        // still has a turn, for their death saves.
        const QVariantMap &r = list.at(at);
        if (!(r.value("kind") == "monster" && r.value("down").toBool()))
            break;
    }
    m_turn = list.at(at).value("key").toString();
    commit();
}

void Encounter::next() { step(1); }
void Encounter::previous() { step(-1); }

bool Encounter::changeHp(const QString &key, const QString &text) {
    for (int i = 0; i < m_list.size(); ++i) {
        QJsonObject o = m_list.at(i).toObject();
        if (o.value("key").toString() != key)
            continue;
        if (o.value("kind").toString() == "pc")
            return m_backend->changeHp(text, o.value("id").toString());
        const QVariantMap parsed = Backend::applyHpInput(text, o.value("hp").toObject().toVariantMap());
        if (!parsed.value("ok").toBool())
            return false;
        o["hp"] = QJsonObject::fromVariantMap(parsed.value("hp").toMap());
        m_list[i] = o;
        commit();
        return true;
    }
    return false;
}

void Encounter::toggleCondition(const QString &key, const QString &name) {
    const QString known = knownCondition(name);
    if (known.isEmpty())
        return;
    for (int i = 0; i < m_list.size(); ++i) {
        QJsonObject o = m_list.at(i).toObject();
        if (o.value("key").toString() != key)
            continue;
        if (o.value("kind").toString() == "pc") {
            m_backend->toggleCondition(known, o.value("id").toString());
            return;
        }
        QJsonArray list;
        bool had = false;
        for (const QJsonValue &v : o.value("conditions").toArray()) {
            if (v.toString() == known)
                had = true;
            else
                list.append(v);
        }
        if (!had)
            list.append(known);
        if (list.isEmpty())
            o.remove("conditions");
        else
            o["conditions"] = list;
        m_list[i] = o;
        commit();
        return;
    }
}

void Encounter::remove(const QString &key) {
    for (int i = 0; i < m_list.size(); ++i) {
        if (m_list.at(i).toObject().value("key").toString() != key)
            continue;
        // Whose turn it was passes on to the next.
        if (m_turn == key) {
            const QList<QVariantMap> list = ordered();
            QString after;
            for (int j = 0; j < list.size(); ++j)
                if (list.at(j).value("key").toString() == key && list.size() > 1)
                    after = list.at((j + 1) % list.size()).value("key").toString();
            m_turn = after;
        }
        m_list.removeAt(i);
        if (m_list.isEmpty()) {
            m_round = 0;
            m_turn.clear();
        }
        commit();
        return;
    }
}

void Encounter::end() {
    // The fight goes in the session log: who, how long, how many fell.
    if (m_round > 0 && hasMonsters()) {
        static const QRegularExpression numbered("^(.*) \\d{1,3}$");
        QStringList kinds;
        QHash<QString, int> counts;
        int total = 0, defeated = 0;
        for (const QVariant &v : rows()) {
            const QVariantMap r = v.toMap();
            if (r.value("kind") != "monster")
                continue;
            ++total;
            if (r.value("down").toBool())
                ++defeated;
            const auto m = numbered.match(r.value("name").toString());
            const QString kind = m.hasMatch() ? m.captured(1) : r.value("name").toString();
            if (!counts.contains(kind))
                kinds << kind;
            ++counts[kind];
        }
        QStringList named;
        for (const QString &kind : kinds)
            named << (counts.value(kind) > 1 ? QStringLiteral("%1 ×%2").arg(kind).arg(counts.value(kind)) : kind);
        m_backend->sessionLog()->add({{"kind", "fight"}, {"monsters", named.join(", ")}, {"rounds", m_round},
                                      {"defeated", defeated}, {"total", total}});
    }
    QJsonArray party;
    for (const QJsonValue &v : m_list) {
        QJsonObject o = v.toObject();
        if (o.value("kind").toString() != "pc")
            continue;
        o.remove("init");
        party.append(o);
    }
    m_list = party;
    m_round = 0;
    m_turn.clear();
    commit();
}

// ---------------------------------------------------------------- monsters

void Encounter::loadMonsters(const QString &rules) {
    const QString r = rules == "2024" ? QStringLiteral("2024") : QStringLiteral("2014");
    if (m_monstersRules == r && !m_monsters.isEmpty())
        return;
    if (m_backend->loading().contains("monsters"))
        return;
    m_backend->runHelper("monsters", {"monsters", r}, [this, r](const QJsonObject &reply) {
        QVariantList list;
        static const QRegularExpression ref("^[a-z0-9_-]{1,100}$");
        for (const QJsonValue &v : reply.value("monsters").toArray()) {
            const QJsonObject e = v.toObject();
            const QString name = cleanText(e.value("name").toString(), 60);
            if (name.isEmpty() || !ref.match(e.value("ref").toString()).hasMatch())
                continue;
            QVariantMap m{{"name", name},
                          {"ref", e.value("ref").toString()},
                          {"group", cleanText(e.value("group").toString(), 60)},
                          {"type", cleanText(e.value("type").toString(), 30)},
                          {"ac", std::clamp(e.value("ac").toInt(), 0, 50)},
                          {"hp", std::clamp(e.value("hp").toInt(), 1, 5000)},
                          {"init", std::clamp(e.value("init").toInt(), -10, 30)}};
            const QString dice = e.value("dice").toString();
            if (rollHp(dice, [](int s) { return s; }) > 0 && dice.size() <= 20)
                m["dice"] = dice;
            list << m;
            if (list.size() >= 4000)
                break;
        }
        m_monsters = list;
        m_monstersRules = r;
        emit monstersChanged();
    });
}
