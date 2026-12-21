// What a character carries, and the sheets it goes onto: the Backend's
// equipment actions, a fresh printable sheet, and new characters from the
// builder.

#include "backend.h"
#include "character.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>

namespace {

const int kMaxWeapons = 30;
const int kMaxItems = 200;
const int kMaxMagic = 50;
const QStringList kCoins{"cp", "sp", "ep", "gp", "pp"};

QString cleanName(const QString &text, int limit = 60) {
    static const QRegularExpression control("[\\x00-\\x1f\\x7f]+");
    return QString(text).replace(control, " ").simplified().left(limit);
}

// The numbers the bar plugin rolls with, for a character with no sheet to
// read them from.
QJsonObject statsFrom(const QJsonObject &derived) {
    QJsonArray weapons;
    int index = 1;
    for (const QJsonValue &v : derived.value("attacks").toArray()) {
        const QJsonObject a = v.toObject();
        weapons.append(QJsonObject{{"index", index++}, {"name", a.value("name")},
                                   {"atk", a.value("bonus").toString().toInt()}, {"damage", a.value("damage")}});
        if (weapons.size() >= 8)
            break;
    }
    const QJsonObject cast = derived.value("spellcasting").toObject();
    return QJsonObject{
        {"abilities", derived.value("abilities")}, {"saves", derived.value("saves")},
        {"skills", derived.value("skills")},       {"weapons", weapons},
        {"initiative", derived.value("initiative")}, {"ac", derived.value("ac")},
        {"speed", derived.value("speed")},         {"passive", derived.value("passive")},
        {"spellAtk", cast.isEmpty() ? QJsonValue() : cast.value("attack")},
        {"spellDc", cast.isEmpty() ? QJsonValue() : cast.value("dc")},
        {"maxHp", derived.value("hpMax")},
        {"currentHp", QJsonValue()}, {"tempHp", QJsonValue()},
    };
}

QJsonObject customWeapon(const QVariantMap &raw) {
    static const QRegularExpression dice("^(\\d{1,2}d\\d{1,3}|\\d{1,3})$");
    const QString damage = raw.value("damage").toString().trimmed().toLower();
    if (!dice.match(damage).hasMatch())
        return {};
    QJsonArray props;
    for (const QVariant &p : raw.value("properties").toList()) {
        const QString text = cleanName(p.toString(), 30).toLower();
        if (!text.isEmpty() && props.size() < 8)
            props.append(text);
    }
    const QString category = raw.value("category").toString() == "simple" ? "simple" : "martial";
    return QJsonObject{{"damage", damage},
                       {"type", cleanName(raw.value("type").toString(), 20).toLower()},
                       {"ranged", raw.value("ranged").toBool()},
                       {"category", category},
                       {"properties", props},
                       {"weight", qBound(0.0, raw.value("weight").toDouble(), 100.0)}};
}

// What was added here rather than on the sheet: proficiencies, feats and
// traits, for writing onto a sheet of its own (sheet.py's added_values).
QJsonObject addedInApp(const QJsonObject &c, const QJsonObject &derived) {
    QJsonArray skills, expertise, saves, profs, feats, traits;
    const QJsonObject extras = c.value("extras").toObject();
    for (const QJsonValue &v : extras.value("profs").toArray()) {
        const QJsonObject p = v.toObject();
        const QString type = p.value("type").toString();
        const QString name = p.value("name").toString();
        if (type == "skill")
            skills.append(name);
        else if (type == "expertise")
            expertise.append(name);
        else if (type == "save")
            saves.append(name);
        else
            profs.append(QJsonObject{{"type", type}, {"name", name}});
    }
    const QString rulesName = Character::rulesOf(c);
    for (const QJsonValue &v : c.value("feats").toArray())
        feats.append(QJsonObject{{"name", v.toString()},
                                 {"hpPerLevel", Character::hpPerLevelOfFeat(v.toString().toLower(), rulesName)}});
    for (const QJsonValue &v : extras.value("traits").toArray()) {
        if (v.isObject())
            traits.append(QJsonObject{{"name", v.toObject().value("name")}, {"text", v.toObject().value("text")}});
        else
            traits.append(QJsonObject{{"name", v.toString()}});
    }
    return QJsonObject{{"prof", derived.value("prof")}, {"level", derived.value("level")},
                       {"skills", skills}, {"expertise", expertise}, {"saves", saves},
                       {"profs", profs}, {"feats", feats}, {"traits", traits}};
}

} // namespace

QVariantMap Backend::derived() const {
    const QVariantMap c = character();
    if (c.isEmpty())
        return {};
    return Character::derive(QJsonObject::fromVariantMap(c)).toVariantMap();
}

QVariantMap Backend::catalog() const { return Character::rules().toVariantMap(); }

QString Backend::guideFor(const QString &className, const QString &rules) {
    const QString slug = Character::slug(className);
    // Blood Hunter and the Mystic have no guide there.
    if (slug.isEmpty() || Character::classData(className).isEmpty()
        || !Character::classData(className).value("guide").toBool(true))
        return {};
    const QString pattern =
        Character::rules().value("guides").toObject().value(rules == "2024" ? "2024" : "2014").toString();
    return QString(pattern).replace("%s", slug);
}

QString Backend::guideUrl() const {
    const QVariantMap c = character();
    return guideFor(c.value("className").toString(), rules());
}

void Backend::openGuide() {
    const QString url = guideUrl();
    if (!url.isEmpty())
        QDesktopServices::openUrl(QUrl(url));
}

void Backend::setNotice(const QVariantMap &notice) {
    m_notice = notice;
    emit noticeChanged();
}

void Backend::dismissNotice() {
    if (!m_notice.isEmpty())
        setNotice({});
}

void Backend::openNoticeFile() {
    const QString path = m_notice.value("path").toString();
    if (!path.isEmpty() && QFileInfo::exists(path))
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void Backend::storeStats(const QString &id, const QJsonObject &stats) {
    if (stats.isEmpty())
        return;
    saveCharacter(id, [&](QJsonObject &o) {
        o["stats"] = stats;
        const int max = stats.value("maxHp").toInt();
        QJsonObject hp = o.value("hp").toObject();
        if (max > 0 && hp.value("max").toInt() != max) {
            hp["current"] = qBound(0, hp.value("current").toInt(max) + max - hp.value("max").toInt(max), max);
            hp["max"] = max;
            o["hp"] = hp;
        }
    });
}

// Numbers read from a sheet before Character Keeper knew weapon mastery have none:
// each such 2024 character's sheet is read again once, quietly, at start.
void Backend::refreshOldStats() {
    for (const QVariant &v : m_characters) {
        const QVariantMap c = v.toMap();
        const QString pdf = c.value("pdf").toString();
        // Stats read before the app knew of masteries (2024 rules) or of a
        // Giff's Firearms Mastery are read again, once.
        const QVariantMap stats = c.value("stats").toMap();
        const bool old = (c.value("rules").toString() == "2024" && !stats.contains("masteries"))
                         || !stats.contains("ignoresLoading");
        if (pdf.isEmpty() || !QFileInfo::exists(pdf) || !old)
            continue;
        const QString id = c.value("id").toString();
        run(
            "stats", {"stats", pdf},
            [this, id](const QJsonObject &reply) {
                QJsonObject stats = reply.value("stats").toObject();
                // Read once: a sheet naming no masteries isn't read again.
                if (!stats.isEmpty() && !stats.contains("masteries"))
                    stats["masteries"] = QJsonArray{};
                if (!stats.isEmpty() && !stats.contains("ignoresLoading"))
                    stats["ignoresLoading"] = false;
                storeStats(id, stats);
                load();
            },
            true, true);
    }
}

bool Backend::editEquipment(const std::function<bool(QJsonObject &, QJsonObject &)> &change) {
    const QString id = character().value("id").toString();
    if (id.isEmpty() || m_leveling)
        return false;
    bool changed = false;
    const bool saved = saveCharacter(id, [&](QJsonObject &o) {
        QJsonObject equipment = o.value("equipment").toObject();
        changed = change(equipment, o);
        if (!changed)
            return;
        o["equipment"] = equipment;
        // A character without a sheet gets the plugin's numbers from here.
        if (o.value("pdf").toString().isEmpty())
            o["stats"] = statsFrom(Character::derive(o));
    });
    if (saved && changed) {
        dismissNotice();
        load();
    }
    return saved && changed;
}

void Backend::addEquipment(const QVariantMap &entry) {
    const QString kind = entry.value("kind").toString();
    const QString name = cleanName(entry.value("name").toString());
    if (name.isEmpty() && kind != "shield")
        return;
    editEquipment([&](QJsonObject &e, QJsonObject &c) {
        if (kind == "weapon") {
            QJsonArray list = e.value("weapons").toArray();
            if (list.size() >= kMaxWeapons)
                return false;
            QJsonObject held{{"name", name}, {"magic", qBound(0, entry.value("magic").toInt(), 3)}};
            // Carried again: no longer one taken out.
            QJsonArray dropped = e.value("dropped").toArray();
            for (int i = dropped.size() - 1; i >= 0; --i)
                if (dropped[i].toString().compare(name, Qt::CaseInsensitive) == 0)
                    dropped.removeAt(i);
            if (dropped.isEmpty())
                e.remove("dropped");
            else
                e["dropped"] = dropped;
            // Another of a plain weapon already carried adds to its count.
            if (!entry.contains("custom") && held.value("magic").toInt() == 0) {
                for (int i = 0; i < list.size(); ++i) {
                    QJsonObject same = list[i].toObject();
                    if (same.value("name").toString().compare(name, Qt::CaseInsensitive) == 0
                        && same.value("magic").toInt() == 0 && !same.contains("custom")) {
                        same["qty"] = qMin(99, same.value("qty").toInt(1) + 1);
                        list[i] = same;
                        e["weapons"] = list;
                        return true;
                    }
                }
            }
            if (entry.contains("custom")) {
                const QJsonObject custom = customWeapon(entry.value("custom").toMap());
                if (custom.isEmpty())
                    return false;
                held["custom"] = custom;
            } else if (Character::weapon(name, Character::rulesOf(c)).isEmpty()) {
                return false;
            }
            list.append(held);
            e["weapons"] = list;
            return true;
        }
        if (kind == "armor") {
            const QJsonObject known = Character::armor(name);
            if (known.isEmpty())
                return false;
            e["armor"] = QJsonObject{{"name", known.value("name")}, {"magic", 0}};
            return true;
        }
        if (kind == "shield") {
            if (e.value("shield").isObject())
                return false;
            e["shield"] = QJsonObject{{"magic", 0}};
            return true;
        }
        if (kind == "magic") {
            QJsonArray list = e.value("magic").toArray();
            if (list.size() >= kMaxMagic)
                return false;
            const QJsonObject known = Character::magicItem(name);
            QJsonObject item{{"name", known.isEmpty() ? name : known.value("name").toString()}, {"attuned", false}};
            // One from a wiki or Open5e brings what Character Keeper read there.
            if (known.isEmpty() && entry.contains("wiki")) {
                const QJsonObject wiki = QJsonObject::fromVariantMap(entry.value("wiki").toMap());
                item["attunement"] = wiki.value("attunement").toBool();
                item["effect"] = Character::checkedEffect(wiki.value("effect").toObject());
                const QString url = wiki.value("url").toString();
                if ((url.startsWith("https://dnd-5e.fandom.com/wiki/") || url.startsWith("https://dnd2024.wikidot.com/magic-item:"))
                    && url.size() < 300)
                    item["url"] = url;
                const QString rarity = wiki.value("rarity").toString();
                if (rarity.size() < 20)
                    item["rarity"] = rarity;
            }
            list.append(item);
            e["magic"] = list;
            return true;
        }
        // Gear, known or not; the same thing again adds to its count.
        QJsonArray list = e.value("items").toArray();
        const int qty = qBound(1, entry.value("qty").toInt() > 0 ? entry.value("qty").toInt() : 1, 9999);
        for (int i = 0; i < list.size(); ++i) {
            QJsonObject item = list[i].toObject();
            if (item.value("name").toString().compare(name, Qt::CaseInsensitive) == 0) {
                item["qty"] = qMin(9999, item.value("qty").toInt() + qty);
                list[i] = item;
                e["items"] = list;
                return true;
            }
        }
        if (list.size() >= kMaxItems)
            return false;
        const QJsonObject known = Character::gear(name);
        const double weight = entry.contains("weight") ? entry.value("weight").toDouble()
                                                       : known.value("weight").toDouble();
        list.append(QJsonObject{{"name", known.isEmpty() ? name : known.value("name").toString()},
                                {"qty", qty},
                                {"weight", qBound(0.0, weight, 1000.0)}});
        e["items"] = list;
        return true;
    });
}

void Backend::changeEquipment(const QString &kind, int index, const QString &what, int amount) {
    editEquipment([&](QJsonObject &e, QJsonObject &c) {
        if (kind == "armor" || kind == "shield") {
            if (!e.value(kind).isObject())
                return false;
            if (what == "remove") {
                e.remove(kind);
                return true;
            }
            if (what != "magic")
                return false;
            QJsonObject worn = e.value(kind).toObject();
            const int magic = qBound(0, worn.value("magic").toInt() + amount, 3);
            if (magic == worn.value("magic").toInt())
                return false;
            worn["magic"] = magic;
            e[kind] = worn;
            return true;
        }
        const QString listName = kind == "weapon" ? "weapons" : kind == "item" ? "items" : kind == "magic" ? "magic" : "";
        if (listName.isEmpty())
            return false;
        QJsonArray list = e.value(listName).toArray();
        if (index < 0 || index >= list.size())
            return false;
        QJsonObject entry = list[index].toObject();
        if (what == "remove" && kind == "weapon" && entry.value("qty").toInt(1) > 1) {
            // One javelin of eight thrown away.
            entry["qty"] = entry.value("qty").toInt() - 1;
            list[index] = entry;
        } else if (what == "remove") {
            list.removeAt(index);
            // Also on the sheet, it stays out of the attacks the next write
            // puts there.
            if (kind == "weapon") {
                QJsonArray dropped = e.value("dropped").toArray();
                const QString name = entry.value("name").toString();
                bool listed = false;
                for (const QJsonValue &v : dropped)
                    listed = listed || v.toString().compare(name, Qt::CaseInsensitive) == 0;
                if (!listed && !name.isEmpty()) {
                    dropped.append(name);
                    while (dropped.size() > 30)
                        dropped.removeFirst();
                    e["dropped"] = dropped;
                }
            }
        } else if (kind == "weapon" && what == "magic") {
            const int magic = qBound(0, entry.value("magic").toInt() + amount, 3);
            if (magic == entry.value("magic").toInt())
                return false;
            entry["magic"] = magic;
            list[index] = entry;
        } else if (kind == "weapon" && what == "mastery") {
            // The 2024 rules: a weapon the character has chosen to master,
            // with the mastery the rules give it.
            if (Character::rulesOf(c) != "2024")
                return false;
            const QString name = entry.value("name").toString();
            QJsonObject build = c.value("build").toObject();
            QJsonArray chosen = build.value("masteries").toArray();
            bool removed = false;
            for (int i = chosen.size() - 1; i >= 0; --i)
                if (chosen[i].toObject().value("weapon").toString().compare(name, Qt::CaseInsensitive) == 0) {
                    chosen.removeAt(i);
                    removed = true;
                }
            if (!removed) {
                const QString mastery = Character::weapon(name, "2024").value("mastery").toString();
                if (mastery.isEmpty() || chosen.size() >= 12)
                    return false;
                chosen.append(QJsonObject{{"weapon", name}, {"mastery", mastery}});
            }
            if (chosen.isEmpty())
                build.remove("masteries");
            else
                build["masteries"] = chosen;
            c["build"] = build;
            return true;
        } else if (kind == "weapon" && what == "proficient") {
            QJsonObject data = entry.value("custom").toObject();
            if (data.isEmpty())
                data = Character::weapon(entry.value("name").toString(), Character::rulesOf(c));
            const bool now = entry.value("proficient").isBool() ? entry.value("proficient").toBool()
                                                                : Character::proficientWith(c, data);
            // Back to following the class when it agrees again.
            if (!now == Character::proficientWith(c, data))
                entry.remove("proficient");
            else
                entry["proficient"] = !now;
            list[index] = entry;
        } else if (kind == "item" && what == "qty") {
            const int qty = entry.value("qty").toInt() + amount;
            if (qty <= 0)
                list.removeAt(index);
            else {
                entry["qty"] = qMin(9999, qty);
                list[index] = entry;
            }
        } else if (kind == "magic" && what == "attune") {
            const bool on = !entry.value("attuned").toBool();
            if (on) {
                int attuned = 0;
                for (const QJsonValue &v : list)
                    attuned += v.toObject().value("attuned").toBool() ? 1 : 0;
                if (attuned >= 3) {
                    fail("attunement-full");
                    return false;
                }
            }
            entry["attuned"] = on;
            list[index] = entry;
        } else {
            return false;
        }
        e[listName] = list;
        return true;
    });
}

void Backend::setCoin(const QString &coin, int value) {
    if (!kCoins.contains(coin))
        return;
    editEquipment([&](QJsonObject &e, QJsonObject &) {
        QJsonObject coins = e.value("coins").toObject();
        const int clamped = qBound(0, value, 10000000);
        if (coins.value(coin).toInt() == clamped && coins.contains(coin))
            return false;
        coins[coin] = clamped;
        e["coins"] = coins;
        return true;
    });
}

void Backend::setCountAmmo(bool on) {
    editEquipment([&](QJsonObject &e, QJsonObject &) {
        if (e.value("countAmmo").toBool() == on)
            return false;
        if (on)
            e["countAmmo"] = true;
        else
            e.remove("countAmmo");
        return true;
    });
}

// Kept where the bar plugin counts it, beside the shots in each gun.
void Backend::setAmmo(const QString &kind, int value) {
    static const QStringList kinds{"bullets", "arrows", "bolts", "slingBullets", "needles", "cells"};
    const QString id = character().value("id").toString();
    if (!kinds.contains(kind) || id.isEmpty() || m_leveling)
        return;
    saveCharacter(id, [&](QJsonObject &o) {
        QJsonObject extras = o.value("extras").toObject();
        QJsonObject table = extras.value("table").toObject();
        QJsonObject ammo = table.value("ammo").toObject();
        ammo[kind] = qBound(0, value, 9999);
        table["ammo"] = ammo;
        extras["table"] = table;
        o["extras"] = extras;
    });
    load();
}

void Backend::changeAcBonus(int amount) {
    editEquipment([&](QJsonObject &e, QJsonObject &) {
        const int now = qBound(-5, e.value("acBonus").toInt() + amount, 10);
        if (now == e.value("acBonus").toInt())
            return false;
        e["acBonus"] = now;
        return true;
    });
}

void Backend::toggleStyle(const QString &name) {
    bool known = false;
    for (const QJsonValue &v : Character::rules().value("styles").toArray())
        known = known || v.toObject().value("name").toString() == name;
    if (!known)
        return;
    editEquipment([&](QJsonObject &, QJsonObject &c) {
        QJsonObject build = c.value("build").toObject();
        QJsonArray styles = build.value("styles").toArray();
        if (styles.contains(name)) {
            for (int i = styles.size() - 1; i >= 0; --i)
                if (styles[i].toString() == name)
                    styles.removeAt(i);
        } else {
            styles.append(name);
        }
        build["styles"] = styles;
        c["build"] = build;
        return true;
    });
}

void Backend::writeEquipment() {
    const QVariantMap c = character();
    const QString pdf = c.value("pdf").toString();
    if (c.isEmpty() || pdf.isEmpty())
        return;
    if (!QFileInfo::exists(pdf)) {
        fail("not-found");
        return;
    }
    const QString id = c.value("id").toString();
    QJsonObject values = Character::derive(QJsonObject::fromVariantMap(c));
    values["added"] = addedInApp(QJsonObject::fromVariantMap(c), values);
    run(
        "apply", {"apply", pdf, "--values", QString::fromUtf8(QJsonDocument(values).toJson(QJsonDocument::Compact))},
        [this, id, pdf](const QJsonObject &reply) {
            storeStats(id, reply.value("stats").toObject());
            load();
            setNotice({{"kind", "applied"}, {"path", pdf}, {"notes", reply.value("notes").toVariant()}});
        },
        true);
}

void Backend::makeSheet() {
    const QVariantMap c = character();
    if (c.isEmpty())
        return;
    QString folder = m_sheetFolder;
    // Beside the character list, so the folder holds everything.
    if (folder.isEmpty())
        folder = QFileInfo(m_storePath).absolutePath();
    if (!QDir().mkpath(folder)) {
        fail("no-folder");
        return;
    }
    // Never over an existing file: Hollis.pdf, then Hollis 2.pdf.
    static const QRegularExpression unsafe("[^\\w \\-]+", QRegularExpression::UseUnicodePropertiesOption);
    QString base = c.value("name").toString();
    base = base.replace(unsafe, "").simplified().left(40);
    if (base.isEmpty())
        base = "Character";
    QString path = folder + "/" + base + ".pdf";
    for (int n = 2; QFileInfo::exists(path) && n < 1000; ++n)
        path = folder + QStringLiteral("/%1 %2.pdf").arg(base).arg(n);

    const QString id = c.value("id").toString();
    const QString source = c.value("pdf").toString();
    const QJsonObject values = Character::derive(QJsonObject::fromVariantMap(c));
    QStringList args{"fill", path, "--values", QString::fromUtf8(QJsonDocument(values).toJson(QJsonDocument::Compact))};
    if (!source.isEmpty() && QFileInfo::exists(source))
        args << "--from" << source;
    run(
        "fill", args,
        [this, id, source, path](const QJsonObject &reply) {
            // A character without a sheet takes this one as theirs: level-ups
            // and equipment are written to it from now on.
            const bool linked = source.isEmpty();
            if (linked) {
                saveCharacter(id, [&](QJsonObject &o) { o["pdf"] = path; });
                storeStats(id, reply.value("stats").toObject());
            }
            load();
            setNotice({{"kind", "sheet"}, {"path", path}, {"linked", linked}, {"notes", reply.value("notes").toVariant()}});
        },
        true);
}

QString Backend::addCharacter(const QVariantMap &raw) {
    const QString name = cleanName(raw.value("name").toString());
    const QString className = cleanName(raw.value("className").toString(), 40);
    if (name.isEmpty() || Character::classData(className).isEmpty())
        return {};

    QJsonObject c{{"name", name},
                  {"className", className},
                  {"xp", 0},
                  {"milestone", raw.value("milestone").toBool()},
                  {"level", 1},
                  {"sheetLevel", 1},
                  {"rules", raw.value("rules").toString() == "2024" ? "2024" : "2014"},
                  {"pdf", ""},
                  {"build", QJsonObject::fromVariantMap(raw.value("build").toMap())},
                  {"equipment", QJsonObject::fromVariantMap(raw.value("equipment").toMap())}};
    const int hp = qBound(1, raw.value("hp").toInt(), 999);
    c["hp"] = QJsonObject{{"max", hp}, {"current", hp}, {"temp", 0}};
    c["stats"] = statsFrom(Character::derive(c));
    // Made above level 1: the levels are earned, and the level-ups that
    // follow add them one at a time, each with its own class and choices.
    const int start = qBound(1, raw.value("startLevel").toInt(), 20);
    if (start > 1) {
        c["level"] = start;
        if (!c.value("milestone").toBool())
            c["xp"] = xpForLevel(start);
    }
    const QString id = insertCharacter(c);
    if (id.isEmpty())
        return {};
    load();
    selectId(id);
    setNotice({{"kind", "created"}, {"name", name}});
    if (start > 1) {
        m_buildingId = id;
        m_buildingTo = start;
        startLevelUp();
    }
    return id;
}

QString Backend::insertCharacter(QJsonObject c) {
    const QString name = c.value("name").toString();
    QFile file(m_storePath);
    QJsonObject root;
    if (file.open(QIODevice::ReadOnly)) {
        root = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
    }
    QJsonArray list = root.value("characters").toArray();
    if (list.size() >= 50) {
        fail("store-full");
        return {};
    }
    // An id like the plugin's: the name in lowercase letters and dashes,
    // with letters beyond a to z spelled out (Bjørn Ærø: bjoern-aeroe) and
    // accents dropped (Zoë: zoe).
    static const QRegularExpression notId("[^a-z0-9]+");
    static const QRegularExpression marks("\\p{M}+", QRegularExpression::UseUnicodePropertiesOption);
    QString base = name.toLower();
    base.replace(QChar(0xe6), "ae").replace(QChar(0xf8), "oe").replace(QChar(0xe5), "aa")
        .replace(QChar(0xdf), "ss").replace(QChar(0x153), "oe").replace(QChar(0xfe), "th").replace(QChar(0xf0), "d");
    base = base.normalized(QString::NormalizationForm_KD).remove(marks).replace(notId, "-");
    base = base.mid(0, 30);
    while (base.startsWith('-'))
        base.remove(0, 1);
    while (base.endsWith('-'))
        base.chop(1);
    if (base.isEmpty())
        base = "character";
    QString id = base;
    auto taken = [&](const QString &candidate) {
        for (const QJsonValue &v : list)
            if (v.toObject().value("id").toString() == candidate)
                return true;
        return false;
    };
    for (int n = 2; taken(id); ++n)
        id = QStringLiteral("%1-%2").arg(base).arg(n);
    c["id"] = id;

    list.append(c);
    root["version"] = root.value("version").toInt(1);
    root["characters"] = list;
    QDir().mkpath(QFileInfo(m_storePath).absolutePath());
    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);
    QSaveFile out(m_storePath);
    out.setDirectWriteFallback(false);
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
        fail("store");
        return {};
    }
    return id;
}

void Backend::importPdf(const QString &path) {
    const QFileInfo info(path);
    if (m_leveling)
        return;
    if (info.suffix().compare("charkeep", Qt::CaseInsensitive) == 0) {
        importShared(path);
        return;
    }
    if (!info.isFile() || info.suffix().compare("pdf", Qt::CaseInsensitive) != 0) {
        fail("unreadable");
        return;
    }
    const QString source = info.absoluteFilePath();
    // Read first, so a PDF that isn't a sheet is never copied.
    run(
        "import", {"read", source},
        [this, source](const QJsonObject &reply) {
            QString name = cleanName(reply.value("name").toString(), 40);
            if (name.isEmpty())
                name = cleanName(QFileInfo(source).completeBaseName(), 40);
            if (name.isEmpty())
                name = "Adventurer";

            // The copy goes beside the list, as Name.pdf, never over a file
            // already there. A sheet already in the folder stays where it is.
            const QString folder = QFileInfo(m_storePath).absolutePath();
            QString sheet = source;
            if (QFileInfo(source).absolutePath() != QFileInfo(folder).absoluteFilePath()) {
                static const QRegularExpression unsafe("[^\\w \\-]+", QRegularExpression::UseUnicodePropertiesOption);
                QString base = QString(name).replace(unsafe, "").simplified().left(40);
                if (base.isEmpty())
                    base = "Character";
                sheet = folder + "/" + base + ".pdf";
                for (int n = 2; QFileInfo::exists(sheet) && n < 1000; ++n)
                    sheet = folder + QStringLiteral("/%1 %2.pdf").arg(base).arg(n);
                if (!QDir().mkpath(folder) || !QFile::copy(source, sheet)) {
                    fail("no-folder");
                    return;
                }
            }

            const bool milestone = reply.value("milestone").toBool();
            const int xp = qBound(0, reply.value("xp").toInt(), 10000000);
            const int sheetLevel = reply.value("level").toInt();
            const int level = milestone ? qBound(1, sheetLevel, 20) : levelForXp(xp);
            QJsonObject c{{"name", name},
                          {"className", cleanName(reply.value("className").toString(), 40)},
                          {"xp", xp},
                          {"milestone", milestone},
                          {"level", level},
                          // The sheet already shows its own level: only levels
                          // gained after this need a level-up.
                          {"sheetLevel", sheetLevel > 0 ? qBound(1, sheetLevel, 20) : level},
                          {"rules", reply.value("rules").toString() == "2024" ? "2024" : "2014"},
                          {"pdf", portablePdf(sheet)},
                          {"hp", QJsonObject{{"max", 0}, {"current", 0}, {"temp", 0}}}};
            // Several classes: each with its level, the first the character's own.
            QJsonArray classes;
            for (const QJsonValue &v : reply.value("classes").toArray()) {
                const QString cls = cleanName(v.toObject().value("name").toString(), 40);
                if (!Character::classData(cls).isEmpty())
                    classes.append(QJsonObject{{"name", cls}, {"level", qBound(1, v.toObject().value("level").toInt(), 20)}});
            }
            if (classes.size() > 1)
                c["build"] = QJsonObject{{"classes", classes}};
            const QString id = insertCharacter(c);
            if (id.isEmpty()) {
                if (sheet != source)
                    QFile::remove(sheet);
                return;
            }
            load();
            selectId(id);
            setNotice({{"kind", "imported"}, {"name", name}, {"path", sheet}, {"copied", sheet != source}});

            // The numbers the bar plugin rolls with, and hit points as the
            // sheet has them.
            run(
                "stats", {"stats", sheet},
                [this, id](const QJsonObject &reply) {
                    const QJsonObject stats = reply.value("stats").toObject();
                    storeStats(id, stats);
                    const int max = stats.value("maxHp").toInt();
                    if (max > 0)
                        saveCharacter(id, [&](QJsonObject &o) {
                            o["hp"] = QJsonObject{{"max", max},
                                                  {"current", qBound(0, stats.value("currentHp").toInt(max), max)},
                                                  {"temp", qMax(0, stats.value("tempHp").toInt())}};
                        });
                    load();
                },
                true, true);
        },
        true);
}

void Backend::loadCatalog(const QString &kind, const QString &rules) {
    static const QStringList kinds{"species", "background", "items"};
    const QString r = rules == "2024" ? QStringLiteral("2024") : QStringLiteral("2014");
    const QString key = kind + "-" + r;
    if (!kinds.contains(kind) || m_catalogs.contains(key) || m_loading.contains("catalog-" + key))
        return;
    runHelper("catalog-" + key, {"catalog", kind, "--rules", r}, [this, key, kind](const QJsonObject &reply) {
        QVariantList entries;
        static const QStringList sources{"fandom", "wikidot", "open5e"};
        for (const QJsonValue &v : reply.value("entries").toArray()) {
            const QJsonObject e = v.toObject();
            const QString name = cleanName(e.value("name").toString());
            const QString from = e.value("from").toString();
            const QString ref = e.value("ref").toString().left(100);
            if (name.isEmpty() || ref.isEmpty() || !sources.contains(from))
                continue;
            // What the rules already know stays as the rules have it.
            if (kind == "items" && !Character::magicItem(name).isEmpty())
                continue;
            entries << QVariantMap{{"name", name}, {"from", from}, {"ref", ref},
                                   {"group", cleanName(e.value("group").toString())},
                                   {"rarity", cleanName(e.value("rarity").toString(), 20)},
                                   {"type", cleanName(e.value("type").toString())},
                                   {"attunement", e.value("attunement").toBool()}};
            if (entries.size() >= 6000)
                break;
        }
        m_catalogs[key] = entries;
        emit catalogsChanged();
    }, true);
}

// A magic item from a catalog: read from where it was listed, then carried.
void Backend::addCatalogItem(const QVariantMap &entry) {
    const QString id = character().value("id").toString();
    const QString from = entry.value("from").toString(), ref = entry.value("ref").toString().left(100);
    if (id.isEmpty() || from.isEmpty() || ref.isEmpty())
        return;
    runHelper("catalog-item", {"entry", ref, "--rules", rules(), "--from", from, "--kind", "items"},
              [this, id](const QJsonObject &reply) {
        // Added to the character it was asked for, if that's still the one shown.
        if (character().value("id").toString() != id)
            return;
        const QJsonObject item = reply.value("entry").toObject();
        addEquipment({{"kind", "magic"}, {"name", item.value("name").toString()}, {"wiki", item.toVariantMap()}});
    });
}

QString Backend::classLine(const QVariantMap &c) const {
    const QJsonObject o = QJsonObject::fromVariantMap(c);
    if (Character::multiclassed(o))
        return Character::classText(o);
    return tr("%1 %2").arg(o.value("className").toString().isEmpty() ? tr("Adventurer") : o.value("className").toString())
        .arg(Character::levelOf(o));
}
