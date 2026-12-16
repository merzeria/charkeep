// At the table: XP, levels and hit points, as the bar plugin keeps them, so
// a player without the plugin (on Windows, say) can do the same here. The
// rules match the plugin's Characters.js; both work on the same list.

#include "backend.h"
#include "sessionlog.h"
#include "character.h"

#include <QJsonArray>
#include <QRandomGenerator>

#include <QRegularExpression>

namespace {

// Below, with the rests.
QJsonObject tableOf(const QJsonObject &o);
void setTable(QJsonObject &o, const QJsonObject &table);

const int kMaxXp = 10000000;  // as the plugin

int levelOf(const QVariantMap &c) {
    return c.value("milestone").toBool() ? qBound(1, c.value("level").toInt(), 20)
                                         : Backend::levelForXp(c.value("xp").toInt());
}

int sheetLevelOf(const QVariantMap &c) {
    return c.contains("sheetLevel") ? qBound(1, c.value("sheetLevel").toInt(), 20) : levelOf(c);
}

} // namespace

QVariantMap Backend::applyXpInput(const QString &text, int current) {
    // Commas, dots and spaces as thousands separators are ignored.
    static const QRegularExpression separators("[\\s,.'_]");
    static const QRegularExpression form("^([+=-]?)(\\d{1,8})$");
    const auto m = form.match(QString(text).remove(separators));
    if (!m.hasMatch())
        return {{"ok", false}};
    const int n = m.captured(2).toInt();
    const QString sign = m.captured(1);
    const qint64 xp = sign == "=" ? n : sign == "-" ? qint64(current) - n : qint64(current) + n;
    return {{"ok", true}, {"xp", int(qBound<qint64>(0, xp, qint64(kMaxXp)))}};
}

QVariantMap Backend::applyLevelInput(const QString &text, int current) {
    static const QRegularExpression form("^([+=-]?)(\\d{1,2})$");
    const auto m = form.match(QString(text).remove(QRegularExpression("\\s")));
    if (!m.hasMatch())
        return {{"ok", false}};
    const int n = m.captured(2).toInt();
    const QString sign = m.captured(1);
    const int level = sign == "+" ? current + n : sign == "-" ? current - n : n;
    return {{"ok", true}, {"level", qBound(1, level, 20)}};
}

QVariantMap Backend::applyHpInput(const QString &text, const QVariantMap &hp) {
    static const QRegularExpression form("^(max|[+=t-]?)(\\d{1,4})$");
    const auto m = form.match(text.toLower().remove(QRegularExpression("\\s+")));
    if (!m.hasMatch())
        return {{"ok", false}};
    const int n = m.captured(2).toInt();
    const QString kind = m.captured(1);
    int max = hp.value("max").toInt();
    int current = hp.value("current").toInt();
    int temp = hp.value("temp").toInt();
    if (kind.isEmpty() || kind == "-") {
        // Temporary hit points soak damage first.
        const int soaked = qMin(temp, n);
        temp -= soaked;
        current = qMax(0, current - (n - soaked));
    } else if (kind == "+") {
        current = max > 0 ? qMin(max, current + n) : current + n;
    } else if (kind == "t") {
        // Temporary hit points don't stack: the higher stays.
        temp = qMax(temp, n);
    } else if (kind == "=") {
        current = max > 0 ? qMin(max, n) : n;
    } else {
        max = qMax(1, n);
        current = qMin(current, max);
    }
    return {{"ok", true}, {"hp", QVariantMap{{"max", max}, {"current", current}, {"temp", temp}}}};
}

bool Backend::giveXp(const QString &text) {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling)
        return false;
    const QString id = c.value("id").toString();
    const bool milestone = c.value("milestone").toBool();
    const QVariantMap parsed = milestone ? applyLevelInput(text, levelOf(c)) : applyXpInput(text, c.value("xp").toInt());
    if (!parsed.value("ok").toBool())
        return false;
    const bool saved = saveCharacter(id, [&](QJsonObject &o) {
        if (milestone)
            o["level"] = parsed.value("level").toInt();
        else
            o["xp"] = parsed.value("xp").toInt();
    });
    if (!saved)
        return true;
    load();
    // A level-up writes the new level itself; until one is due, the sheet
    // gets the XP straight away.
    queueSheetWrite(id, false);
    return true;
}

bool Backend::changeHp(const QString &text, const QString &who) {
    const QVariantMap c = characterWithId(who);
    if (c.isEmpty() || (m_leveling && c.value("id") == character().value("id")))
        return false;
    const QVariantMap parsed = applyHpInput(text, c.value("hp").toMap());
    if (!parsed.value("ok").toBool())
        return false;
    const QString id = c.value("id").toString();
    const int before = c.value("hp").toMap().value("current").toInt();
    const bool hasMax = c.value("hp").toMap().value("max").toInt() > 0;
    const QString lower = text.toLower().trimmed();
    const bool damage = !lower.isEmpty() && (lower[0].isDigit() || lower[0] == '-');
    if (saveCharacter(id, [&](QJsonObject &o) {
            o["hp"] = QJsonObject::fromVariantMap(parsed.value("hp").toMap());
            QJsonObject table = tableOf(o);
            QJsonObject saves = table.value("deathSaves").toObject();
            if (o.value("hp").toObject().value("current").toInt() > 0) {
                // Back on their feet: the saves start over.
                table.remove("deathSaves");
            } else if (hasMax && before == 0 && damage) {
                // Damage while down is a failed death save.
                saves["fail"] = std::min(3, saves.value("fail").toInt() + 1);
                table["deathSaves"] = saves;
            }
            setTable(o, table);
        })) {
        load();
        queueSheetWrite(id, true);
    }
    return true;
}

namespace {

// What's used is kept in extras.table, which the bar plugin passes through.
QJsonObject tableOf(const QJsonObject &o) {
    return o.value("extras").toObject().value("table").toObject();
}

void setTable(QJsonObject &o, const QJsonObject &table) {
    QJsonObject extras = o.value("extras").toObject();
    extras["table"] = table;
    o["extras"] = extras;
}

QHash<QString, int> modsOf(const QJsonObject &derived) {
    QHash<QString, int> mods;
    const QJsonObject abilities = derived.value("abilities").toObject();
    for (auto it = abilities.begin(); it != abilities.end(); ++it)
        mods.insert(it.key(), it.value().toObject().value("mod").toInt());
    return mods;
}

// Brings back what a rest does: on a short rest, all of a "short" resource
// and one of a "shortOne"; on a long rest, everything.
QStringList recover(QJsonObject &o, bool longRest) {
    const QJsonObject derived = Character::derive(o);
    QJsonObject table = tableOf(o);
    QJsonObject used = table.value("used").toObject();
    QStringList back;
    for (const QJsonValue &v : derived.value("resources").toArray()) {
        const QJsonObject r = v.toObject();
        const QString name = r.value("name").toString();
        const int spent = r.value("used").toInt();
        if (spent <= 0)
            continue;
        const QString recharge = r.value("recharge").toString();
        int now = spent;
        if (longRest || recharge == "short")
            now = 0;
        else if (recharge == "shortOne")
            now = spent - 1;
        if (now == spent)
            continue;
        back << name;
        if (now > 0)
            used[name] = now;
        else
            used.remove(name);
    }
    table["used"] = used;
    // Spell slots: all on a long rest; a warlock's pact slots on a short one
    // too. "@slots" is said as "Spell slots" in the window.
    const bool slotsUsed = !table.value("slotsUsed").toObject().isEmpty();
    const bool pactUsed = table.value("pactUsed").toInt() > 0;
    if ((longRest && slotsUsed) || pactUsed)
        back << QStringLiteral("@slots");
    if (longRest)
        table.remove("slotsUsed");
    table.remove("pactUsed");
    setTable(o, table);
    return back;
}

} // namespace

void Backend::longRest() {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling)
        return;
    const QString id = c.value("id").toString();
    const int max = c.value("hp").toMap().value("max").toInt();
    const int before = c.value("hp").toMap().value("current").toInt();
    QStringList back;
    m_log->hush(id);
    if (!saveCharacter(id, [&](QJsonObject &o) {
            if (max > 0)
                o["hp"] = QJsonObject{{"max", max}, {"current", max}, {"temp", 0}};
            back = recover(o, true);
            QJsonObject rested = tableOf(o);
            rested.remove("deathSaves");
            const int tired = rested.value("exhaustion").toInt();
            if (tired > 0) {
                back << QStringLiteral("@exhaustion");
                if (tired > 1)
                    rested["exhaustion"] = tired - 1;
                else
                    rested.remove("exhaustion");
            }
            setTable(o, rested);
            // Hit dice: all of them in the 2024 rules, half (at least one)
            // in the 2014 ones.
            QJsonObject table = tableOf(o);
            const int level = Character::levelOf(o);
            const int regained = Character::rulesOf(o) == "2024" ? level : std::max(1, level / 2);
            const int used = std::max(0, Character::hitDiceUsed(o) - regained);
            if (used > 0)
                table["hitDiceUsed"] = used;
            else
                table.remove("hitDiceUsed");
            setTable(o, table);
        }))
        return;
    load();
    m_log->add({{"kind", "rest"}, {"long", true}, {"id", id}, {"name", c.value("name")}, {"healed", std::max(0, max - before)}});
    if (max > 0)
        queueSheetWrite(id, true);
    setNotice({{"kind", "longRest"}, {"name", c.value("name")}, {"back", back}});
}

void Backend::shortRest(int dice, int rolled) {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling)
        return;
    const QString id = c.value("id").toString();
    QVariantList rolls;
    int healed = 0;
    int spent = 0;
    int con = 0;
    QStringList back;
    m_log->hush(id);
    if (!saveCharacter(id, [&](QJsonObject &o) {
            const QJsonObject derived = Character::derive(o);
            const int die = derived.value("hitDie").toInt();
            con = modsOf(derived).value("con");
            spent = die > 0 ? std::clamp(dice, 0, derived.value("hitDiceLeft").toInt()) : 0;
            // Each die heals its roll plus Constitution, at least 1.
            if (spent > 0 && rolled >= 0) {
                healed = std::max(spent, rolled + spent * con);
            } else {
                // Several classes: each die at its own size, largest first.
                const QJsonArray sizes = derived.value("hitDiceList").toArray();
                for (int i = 0; i < spent; ++i) {
                    const int size = i < sizes.size() ? sizes[i].toInt() : die;
                    const int roll = int(QRandomGenerator::global()->bounded(1, size + 1));
                    rolls << roll;
                    healed += std::max(1, roll + con);
                }
            }
            QJsonObject hp = o.value("hp").toObject();
            const int max = hp.value("max").toInt();
            const int before = hp.value("current").toInt();
            if (spent > 0 && max > 0) {
                hp["current"] = std::min(max, before + healed);
                healed = hp.value("current").toInt() - before;
                o["hp"] = hp;
            }
            QJsonObject table = tableOf(o);
            if (spent > 0)
                table["hitDiceUsed"] = Character::hitDiceUsed(o) + spent;
            setTable(o, table);
            back = recover(o, false);
        }))
        return;
    load();
    m_log->add({{"kind", "rest"}, {"long", false}, {"id", id}, {"name", c.value("name")}, {"dice", spent}, {"healed", healed}});
    if (spent > 0)
        queueSheetWrite(id, true);
    setNotice({{"kind", "shortRest"}, {"name", c.value("name")}, {"dice", spent}, {"healed", healed},
               {"rolls", rolls}, {"con", con}, {"back", back}});
}

void Backend::useResource(const QString &name, int count) {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling || count == 0)
        return;
    bool spent = false;
    if (saveCharacter(c.value("id").toString(), [&](QJsonObject &o) {
            for (const QJsonValue &v : Character::derive(o).value("resources").toArray()) {
                const QJsonObject r = v.toObject();
                if (r.value("name").toString() != name)
                    continue;
                QJsonObject table = tableOf(o);
                QJsonObject used = table.value("used").toObject();
                const int now = std::clamp(r.value("used").toInt() + count, 0, r.value("max").toInt());
                spent = now > r.value("used").toInt();
                if (now > 0)
                    used[name] = now;
                else
                    used.remove(name);
                table["used"] = used;
                setTable(o, table);
            }
        })) {
        load();
        if (spent)
            m_log->add({{"kind", "resource"}, {"id", c.value("id")}, {"name", c.value("name")}, {"resource", name}});
    }
}

QVariantMap Backend::knownResource(const QString &name) const {
    const QVariantMap c = character();
    const QJsonObject o = QJsonObject::fromVariantMap(c);
    const QJsonObject known = Character::knownResource(name.trimmed(), Character::rulesOf(o));
    if (known.isEmpty())
        return {};
    QJsonObject r = known;
    r.remove("from");
    const QHash<QString, int> mods = modsOf(Character::derive(o));
    return {{"name", known.value("name").toString()},
            {"max", Character::resourceMax(r, Character::levelOf(o), mods)},
            {"recharge", known.value("recharge").toString()}};
}

QString Backend::addResource(const QString &rawName, int max, const QString &recharge) {
    const QVariantMap c = character();
    const QString name = rawName.simplified().left(40);
    if (c.isEmpty() || name.isEmpty())
        return QStringLiteral("name");
    const QJsonObject o = QJsonObject::fromVariantMap(c);
    for (const QJsonValue &v : Character::derive(o).value("resources").toArray())
        if (v.toObject().value("name").toString().compare(name, Qt::CaseInsensitive) == 0)
            return QStringLiteral("exists");
    const QJsonObject known = Character::knownResource(name, Character::rulesOf(o));
    if (known.isEmpty() && (max < 1 || max > 99))
        return QStringLiteral("max");
    QJsonObject entry{{"name", known.isEmpty() ? name : known.value("name").toString()}};
    if (known.isEmpty()) {
        entry["max"] = max;
        entry["recharge"] = recharge == "short" || recharge == "shortOne" ? recharge : QStringLiteral("long");
    }
    if (!saveCharacter(c.value("id").toString(), [&](QJsonObject &o) {
            QJsonObject table = tableOf(o);
            QJsonArray custom = table.value("custom").toArray();
            if (custom.size() >= 20)
                return;
            custom.append(entry);
            table["custom"] = custom;
            setTable(o, table);
        }))
        return QStringLiteral("store");
    load();
    return {};
}

void Backend::removeResource(const QString &name) {
    const QVariantMap c = character();
    if (c.isEmpty())
        return;
    if (saveCharacter(c.value("id").toString(), [&](QJsonObject &o) {
            QJsonObject table = tableOf(o);
            QJsonArray custom;
            for (const QJsonValue &v : table.value("custom").toArray())
                if (v.toObject().value("name").toString().compare(name, Qt::CaseInsensitive) != 0)
                    custom.append(v);
            table["custom"] = custom;
            QJsonObject used = table.value("used").toObject();
            used.remove(name);
            table["used"] = used;
            setTable(o, table);
        }))
        load();
}

void Backend::queueSheetWrite(const QString &id, bool soon) {
    if (!m_sheetWrites.contains(id))
        m_sheetWrites << id;
    if (soon)
        m_sheetWrite.start();
    else
        flushSheetWrites();
}

void Backend::flushSheetWrites() {
    if (m_sheetWrites.isEmpty())
        return;
    // One write at a time; the rest wait their turn.
    if (m_loading.contains("sheet-write")) {
        m_sheetWrite.start();
        return;
    }
    const QString id = m_sheetWrites.takeFirst();
    QVariantMap c;
    for (const QVariant &v : std::as_const(m_characters))
        if (v.toMap().value("id").toString() == id)
            c = v.toMap();
    const QString pdf = c.value("pdf").toString();
    // No sheet to write, or a level-up due that will write it all.
    if (pdf.isEmpty() || levelOf(c) > sheetLevelOf(c)) {
        flushSheetWrites();
        return;
    }
    // Several classes go on the sheet written out, "Fighter 3 / Wizard 2".
    const QJsonObject asJson = QJsonObject::fromVariantMap(c);
    const QString classBox = Character::multiclassed(asJson) ? Character::classText(asJson) : c.value("className").toString();
    QStringList args{"write", pdf, "--level", QString::number(sheetLevelOf(c)), "--class", classBox};
    if (c.value("milestone").toBool())
        args << "--milestone";
    else
        args << "--xp" << QString::number(c.value("xp").toInt());
    const QVariantMap hp = c.value("hp").toMap();
    if (hp.value("max").toInt() > 0)
        args << "--hp-current" << QString::number(hp.value("current").toInt()) << "--hp-temp"
             << QString::number(hp.value("temp").toInt());
    run("sheet-write", args, [this](const QJsonObject &) { flushSheetWrites(); }, true);
}

void Backend::setFilePicker(FilePicker *picker) {
    m_picker = picker;
    if (!picker)
        return;
    connect(picker, &FilePicker::openSelected, this, [this](const QUrl &url) {
        const QString kind = std::exchange(m_pickFor, QString());
        if (kind == "folder") {
            if (url.isLocalFile())
                dataFolderChosen(url.toLocalFile());
        } else if (!kind.isEmpty())
            setPicture(kind, url);
        else if (url.isLocalFile())
            importPdf(url.toLocalFile());
    });
    connect(picker, &FilePicker::failed, this, [this](const QString &) { fail("file-chooser"); });
}

void Backend::addFromPdf() {
    if (m_picker && !m_leveling) {
        m_pickFor.clear();
        m_picker->openPdf();
    }
}
