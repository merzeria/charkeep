#include "character.h"

#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStringList>
#include <algorithm>
#include <cmath>

namespace Character {

namespace {

const QStringList kAbilities = {"str", "dex", "con", "int", "wis", "cha"};

QJsonArray arrayOf(const QJsonObject &o, const QString &key) { return o.value(key).toArray(); }
QJsonObject objectOf(const QJsonObject &o, const QString &key) { return o.value(key).toObject(); }

bool listHas(const QJsonArray &list, const QString &value) {
    for (const QJsonValue &v : list)
        if (v.toString().compare(value, Qt::CaseInsensitive) == 0)
            return true;
    return false;
}

QStringList propertiesOf(const QJsonObject &weapon) {
    QStringList out;
    for (const QJsonValue &p : weapon.value("properties").toArray())
        out << p.toString().toLower();
    return out;
}

// What a weapon with Ammunition fires, by the kinds the bar plugin counts.
QString ammoKind(const QString &weaponName, bool firearm) {
    const QString n = weaponName.toLower();
    if (n.contains("laser") || n.contains("antimatter"))
        return QStringLiteral("cells");
    if (firearm)
        return QStringLiteral("bullets");
    if (n.contains("crossbow"))
        return QStringLiteral("bolts");
    if (n.contains("bow"))
        return QStringLiteral("arrows");
    if (n.contains("sling"))
        return QStringLiteral("slingBullets");
    if (n.contains("blowgun"))
        return QStringLiteral("needles");
    return {};
}

bool hasProperty(const QStringList &props, const QString &start) {
    return std::any_of(props.begin(), props.end(), [&](const QString &p) { return p.startsWith(start); });
}

QString capitalized(const QString &text) {
    return text.isEmpty() ? text : text.left(1).toUpper() + text.mid(1);
}

// "1d8" plus a bonus: "1d8+3"; a flat "1" plus 3 is "4".
QString damageText(const QString &dice, int bonus) {
    if (dice.isEmpty())
        return {};
    if (!dice.contains('d')) {
        return QString::number(std::max(1, dice.toInt() + bonus));
    }
    if (bonus == 0)
        return dice;
    return dice + (bonus > 0 ? "+" : "") + QString::number(bonus);
}

// The names of the feats and fighting styles the character has, lowercased.
QStringList featNames(const QJsonObject &c) {
    QStringList out;
    auto add = [&](const QJsonArray &list) {
        for (const QJsonValue &v : list) {
            const QString name = v.isObject() ? v.toObject().value("name").toString() : v.toString();
            if (!name.isEmpty())
                out << name.toLower();
        }
    };
    add(arrayOf(c, "feats"));
    add(arrayOf(objectOf(c, "build"), "feats"));
    for (const QString &style : stylesOf(c))
        out << style.toLower();
    return out;
}

// The rules' entry for a feat the character has, matched by the start of
// its name, so "Resilient (Wisdom)" finds Resilient.
QJsonObject featData(const QString &name, const QString &rulesName) {
    QJsonObject found;
    for (const QJsonValue &v : rules().value("feats").toArray()) {
        const QJsonObject f = v.toObject();
        const QString rulesOfFeat = f.value("rules").toString();
        if (!rulesOfFeat.isEmpty() && rulesOfFeat != rulesName)
            continue;
        if (name.startsWith(f.value("name").toString().toLower()))
            found = f;
    }
    return found;
}

// What every feat the character has adds up to, for one effect.
int featSum(const QStringList &feats, const QString &rulesName, const QString &key) {
    int sum = 0;
    for (const QString &f : feats)
        sum += featData(f, rulesName).value(key).toInt();
    return sum;
}

// A list from the feats, such as the armor they train.
QJsonArray featList(const QStringList &feats, const QString &rulesName, const QString &key) {
    QJsonArray out;
    for (const QString &f : feats) {
        const QJsonObject data = featData(f, rulesName);
        const QJsonArray list = data.value(rulesName == "2024" && data.contains(key + "2024") ? key + "2024" : key).toArray();
        for (const QJsonValue &v : list)
            out.append(v);
    }
    return out;
}

// The abilities "Resilient (Wisdom)" makes a character proficient in saves of.
QStringList resilientSaves(const QStringList &feats) {
    static const QHash<QString, QString> names{{"strength", "str"}, {"dexterity", "dex"}, {"constitution", "con"},
                                               {"intelligence", "int"}, {"wisdom", "wis"}, {"charisma", "cha"},
                                               {"str", "str"}, {"dex", "dex"}, {"con", "con"},
                                               {"int", "int"}, {"wis", "wis"}, {"cha", "cha"}};
    QStringList out;
    static const QRegularExpression choice("^resilient\\s*\\(\\s*(\\w+)\\s*\\)");
    for (const QString &f : feats) {
        const auto m = choice.match(f);
        if (m.hasMatch() && names.contains(m.captured(1)))
            out << names.value(m.captured(1));
    }
    return out;
}

// What the player added by hand: bonuses, and proficiencies by kind.
int bonusOf(const QJsonObject &c, const QString &key) {
    return objectOf(objectOf(c, "extras"), "bonuses").value(key).toInt();
}

QStringList extraProfs(const QJsonObject &c, const QString &type) {
    QStringList out;
    for (const QJsonValue &v : arrayOf(objectOf(c, "extras"), "profs")) {
        const QJsonObject p = v.toObject();
        if (p.value("type").toString() == type)
            out << p.value("name").toString();
    }
    return out;
}

bool hasFeat(const QStringList &feats, const QString &name) {
    return std::any_of(feats.begin(), feats.end(), [&](const QString &f) { return f.startsWith(name.toLower()); });
}

// The magic items whose effects apply: carried ones that need no
// attunement, and attuned ones.
QList<QJsonObject> activeEffects(const QJsonObject &equipment) {
    QList<QJsonObject> out;
    for (const QJsonValue &v : equipment.value("magic").toArray()) {
        const QJsonObject item = v.toObject();
        // A known item's effect, or what the D&D 5e Wiki's page said.
        QJsonObject known = magicItem(item.value("name").toString());
        if (known.isEmpty())
            known = QJsonObject{{"attunement", item.value("attunement").toBool()},
                                {"effect", checkedEffect(item.value("effect").toObject())}};
        if (known.value("attunement").toBool() && !item.value("attuned").toBool())
            continue;
        out << known.value("effect").toObject();
    }
    return out;
}

int effectSum(const QList<QJsonObject> &effects, const QString &key) {
    int sum = 0;
    for (const QJsonObject &e : effects)
        sum += e.value(key).toInt();
    return sum;
}

QString spellAbility(const QJsonObject &c) {
    const QString ability = classData(c.value("className").toString()).value("spellcasting").toString();
    if (!ability.isEmpty())
        return ability;
    // Fighters and rogues who cast do so with Intelligence.
    const QString sub = objectOf(c, "subclass").value("name").toString().toLower();
    if (sub.contains("eldritch knight") || sub.contains("arcane trickster"))
        return "int";
    return {};
}

const QStringList kSkillAbility = {"acrobatics:dex", "animalHandling:wis", "arcana:int", "athletics:str",
                                   "deception:cha", "history:int", "insight:wis", "intimidation:cha",
                                   "investigation:int", "medicine:wis", "nature:int", "perception:wis",
                                   "performance:cha", "persuasion:cha", "religion:int", "sleightOfHand:dex",
                                   "stealth:dex", "survival:wis"};

}  // namespace

const QJsonObject &rules() {
    static const QJsonObject data = [] {
        QFile file(":/rules.json");
        if (!file.open(QIODevice::ReadOnly))
            return QJsonObject();
        return QJsonDocument::fromJson(file.readAll()).object();
    }();
    return data;
}

QString slug(const QString &className) {
    static const QRegularExpression word("[a-z]+");
    const auto match = word.match(className.toLower());
    return match.hasMatch() ? match.captured(0) : QString();
}

QJsonObject classData(const QString &className) {
    return rules().value("classes").toObject().value(slug(className)).toObject();
}

QString classTitle(const QString &key) {
    const QString name = rules().value("classes").toObject().value(key).toObject().value("name").toString();
    return name.isEmpty() ? key.left(1).toUpper() + key.mid(1) : name;
}

bool classInRules(const QString &key, const QString &rulesName) {
    const QString only = rules().value("classes").toObject().value(key).toObject().value("rules").toString();
    return only.isEmpty() || only == rulesName;
}

QString rulesOf(const QJsonObject &c) {
    // As for the wiki: a character whose sheet doesn't say is a 2014 one.
    const QString r = c.value("rules").toString();
    return r == "2024" ? r : QStringLiteral("2014");
}

int levelOf(const QJsonObject &c) {
    const int sheet = c.value("sheetLevel").toInt();
    return std::clamp(sheet > 0 ? sheet : c.value("level").toInt(1), 1, 20);
}

int profBonus(int level) { return 2 + (std::clamp(level, 1, 20) - 1) / 4; }

int modifier(int score) { return static_cast<int>(std::floor((score - 10) / 2.0)); }

QString signedText(int n) { return n >= 0 ? "+" + QString::number(n) : QString::number(n); }

QJsonObject weapon(const QString &name, const QString &rulesName) {
    QJsonObject fallback;
    for (const QJsonValue &v : rules().value("weapons").toArray()) {
        const QJsonObject w = v.toObject();
        if (w.value("name").toString().compare(name, Qt::CaseInsensitive) != 0)
            continue;
        const QString r = w.value("rules").toString();
        if (r == rulesName)
            return w;
        if (r == "both")
            fallback = w;
        else if (fallback.isEmpty())
            fallback = w;
    }
    return fallback;
}

static QJsonObject findByName(const QString &list, const QString &name) {
    for (const QJsonValue &v : rules().value(list).toArray())
        if (v.toObject().value("name").toString().compare(name, Qt::CaseInsensitive) == 0)
            return v.toObject();
    return {};
}

QJsonObject armor(const QString &name) { return findByName("armor", name); }
QJsonObject magicItem(const QString &name) { return findByName("magicItems", name); }
QJsonObject gear(const QString &name) { return findByName("gear", name); }

static QJsonObject speciesData(const QJsonObject &c) {
    const QString name = objectOf(c, "build").value("species").toString();
    for (const QJsonValue &v : rules().value("species").toObject().value(rulesOf(c)).toArray())
        if (v.toObject().value("name").toString() == name)
            return v.toObject();
    return {};
}

bool proficientWith(const QJsonObject &c, const QJsonObject &w) {
    QJsonArray granted = classProficiencies(c, "weapons");
    for (const QJsonValue &v : speciesData(c).value("weapons").toArray())
        granted.append(v);
    for (const QJsonValue &v : objectOf(c, "build").value("weapons").toArray())
        granted.append(v);
    for (const QJsonValue &v : featList(featNames(c), rulesOf(c), "weapons"))
        granted.append(v);
    for (const QString &w : extraProfs(c, "weapon"))
        granted.append(w.toLower());

    const QString category = w.value("category").toString();
    const QString name = w.value("name").toString();
    const QStringList props = propertiesOf(w);
    for (const QJsonValue &v : granted) {
        const QString g = v.toString().toLower();
        if (g == category)
            return true;
        if (g.startsWith(category + ":") && hasProperty(props, g.section(':', 1)))
            return true;
        if (g == "firearms" && (hasProperty(props, "firearm") || name == "Pistol" || name == "Musket"))
            return true;
        if (g == name.toLower())
            return true;
    }
    return false;
}

QJsonObject kit(const QString &className, const QString &rulesName) {
    const QJsonObject cls = classData(className);
    QJsonObject equipment = kitOf(cls.value("kit").toArray(), rulesName);
    equipment["coins"] = QJsonObject{{"gp", cls.value("kitGold").toInt()}};
    return equipment;
}

QJsonObject kitOf(const QJsonArray &names, const QString &rulesName) {
    QJsonArray weapons, items;
    QJsonObject equipment;
    for (const QJsonValue &v : names) {
        const QString name = v.toString();
        if (!weapon(name, rulesName).isEmpty()) {
            // Eight javelins are one entry of eight.
            bool stacked = false;
            for (int i = 0; i < weapons.size() && !stacked; ++i) {
                QJsonObject held = weapons[i].toObject();
                if (held.value("name").toString() == name) {
                    held["qty"] = held.value("qty").toInt(1) + 1;
                    weapons[i] = held;
                    stacked = true;
                }
            }
            if (!stacked)
                weapons.append(QJsonObject{{"name", name}, {"magic", 0}});
        } else if (!armor(name).isEmpty()) {
            equipment["armor"] = QJsonObject{{"name", name}, {"magic", 0}};
        } else if (name == "Shield") {
            equipment["shield"] = QJsonObject{{"magic", 0}};
        } else {
            bool merged = false;
            for (int i = 0; i < items.size(); ++i) {
                QJsonObject item = items[i].toObject();
                if (item.value("name").toString() == name) {
                    item["qty"] = item.value("qty").toInt() + 1;
                    items[i] = item;
                    merged = true;
                }
            }
            if (!merged)
                items.append(QJsonObject{{"name", name}, {"qty", 1}, {"weight", gear(name).value("weight").toDouble()}});
        }
    }
    equipment["weapons"] = weapons;
    equipment["items"] = items;
    return equipment;
}

QJsonObject checkedEffect(const QJsonObject &effect) {
    QJsonObject out;
    for (const char *key : {"ac", "saves", "spellAttack", "spellDc", "unarmoredAc"}) {
        const int n = effect.value(key).toInt();
        if (n != 0)
            out[key] = qBound(-3, n, 3);
    }
    QJsonObject scores;
    const QJsonObject given = effect.value("score").toObject();
    for (const QString &a : kAbilities)
        if (given.value(a).isDouble())
            scores[a] = qBound(1, given.value(a).toInt(), 30);
    if (!scores.isEmpty())
        out["score"] = scores;
    return out;
}

int hpPerLevel(const QJsonObject &c) {
    return speciesData(c).value("hpPerLevel").toInt() + objectOf(c, "build").value("hpPerLevel").toInt()
           + featSum(featNames(c), rulesOf(c), "hpPerLevel");
}

int hpPerLevelOfFeat(const QString &feat, const QString &rulesName) {
    return featData(feat.toLower(), rulesName).value("hpPerLevel").toInt();
}

QList<QPair<QString, QString>> masteriesOf(const QJsonObject &c) {
    // Chosen here first, then as the sheet names them ("Shotgun (Push)").
    static const QStringList known{"Cleave", "Graze", "Nick", "Push", "Sap", "Slow", "Topple", "Vex"};
    QList<QPair<QString, QString>> out;
    QStringList seen;
    auto add = [&](const QJsonArray &list) {
        for (const QJsonValue &v : list) {
            const QJsonObject m = v.toObject();
            const QString weapon = m.value("weapon").toString().simplified().left(40);
            QString mastery;
            for (const QString &k : known)
                if (k.compare(m.value("mastery").toString(), Qt::CaseInsensitive) == 0)
                    mastery = k;
            if (weapon.isEmpty() || mastery.isEmpty() || seen.contains(weapon.toLower()) || out.size() >= 12)
                continue;
            seen << weapon.toLower();
            out.append({weapon, mastery});
        }
    };
    add(objectOf(c, "build").value("masteries").toArray());
    add(objectOf(c, "stats").value("masteries").toArray());
    return out;
}

int masteryCount(const QString &className, int level) {
    const QString s = slug(className);
    if (level < 1)
        return 0;
    if (s == "fighter")
        return level >= 16 ? 6 : level >= 10 ? 5 : level >= 4 ? 4 : 3;
    if (s == "barbarian")
        return level >= 10 ? 4 : level >= 4 ? 3 : 2;
    if (s == "paladin" || s == "ranger" || s == "rogue")
        return 2;
    return 0;
}

QJsonObject derive(const QJsonObject &c) {
    const QJsonObject build = objectOf(c, "build");
    const QJsonObject equipment = objectOf(c, "equipment");
    const QJsonObject stats = objectOf(c, "stats");
    const QString rulesName = rulesOf(c);
    const QString className = c.value("className").toString();
    const QJsonObject cls = classData(className);
    const QJsonObject species = speciesData(c);
    const int level = levelOf(c);
    const int prof = profBonus(level);
    const QStringList feats = featNames(c);
    const QList<QJsonObject> effects = activeEffects(equipment);
    QJsonArray warnings;

    // Ability scores: the builder's, or the sheet's, raised by items that
    // set a score (an Amulet of Health makes Constitution 19).
    QJsonObject abilities;
    QHash<QString, int> mod;
    for (const QString &a : kAbilities) {
        int score = 10;
        if (build.value("abilities").toObject().contains(a))
            score = build.value("abilities").toObject().value(a).toInt(10);
        else if (stats.value("abilities").toObject().value(a).toObject().value("score").isDouble())
            score = stats.value("abilities").toObject().value(a).toObject().value("score").toInt();
        for (const QJsonObject &e : effects)
            score = std::max(score, e.value("score").toObject().value(a).toInt(0));
        score = std::clamp(score, 1, 30);
        mod[a] = modifier(score);
        abilities[a] = QJsonObject{{"score", score}, {"mod", mod[a]}};
    }

    // A sheet's own saves, skills, speed and passives already count what
    // the player wrote on it; bonuses added here are for the rest.
    const bool fromSheet = !c.value("pdf").toString().isEmpty() && !build.contains("skills");
    const int saveBonus = effectSum(effects, "saves");
    QJsonObject saves;
    for (const QString &a : kAbilities) {
        double level = 0;
        if (build.contains("saves"))
            level = listHas(build.value("saves").toArray(), a) ? 1 : 0;
        else if (stats.value("saves").toObject().contains(a))
            level = stats.value("saves").toObject().value(a).toObject().value("prof").toDouble();
        else
            level = listHas(cls.value("saves").toArray(), a) ? 1 : 0;
        if (!fromSheet && (extraProfs(c, "save").contains(a) || resilientSaves(feats).contains(a)))
            level = std::max(level, 1.0);
        saves[a] = QJsonObject{{"value", mod[a] + static_cast<int>(std::floor(level * prof)) + saveBonus
                                             + (fromSheet ? 0 : bonusOf(c, "saves"))},
                               {"prof", level}};
    }

    QJsonObject skills;
    for (const QString &pair : kSkillAbility) {
        const QString key = pair.section(':', 0, 0), ability = pair.section(':', 1);
        double level = 0;
        if (build.contains("skills")) {
            level = listHas(build.value("skills").toArray(), key) ? 1 : 0;
            if (listHas(build.value("expertise").toArray(), key))
                level = 2;
        } else if (stats.value("skills").toObject().contains(key)) {
            level = stats.value("skills").toObject().value(key).toObject().value("prof").toDouble();
        }
        if (!fromSheet) {
            if (extraProfs(c, "skill").contains(key))
                level = std::max(level, 1.0);
            if (extraProfs(c, "expertise").contains(key))
                level = 2;
        }
        skills[key] = QJsonObject{{"value", mod[ability] + static_cast<int>(std::floor(level * prof))},
                                  {"prof", level}, {"ability", ability}};
    }
    const int passive = 10 + skills.value("perception").toObject().value("value").toInt()
                        + (fromSheet ? 0 : featSum(feats, rulesName, "passive") + bonusOf(c, "passive"));

    int initiative = mod["dex"] + bonusOf(c, "initiative");
    if (hasFeat(feats, "alert"))
        initiative += rulesName == "2024" ? prof : 5;

    // Armor Class, and the parts it is made of.
    QJsonArray acParts;
    const QJsonObject worn = equipment.value("armor").toObject();
    QJsonObject armorData = armor(worn.value("name").toString());
    if (armorData.isEmpty() && worn.value("base").isDouble())
        armorData = QJsonObject{{"name", worn.value("name")}, {"type", worn.value("type").toString("light")},
                                {"base", worn.value("base")}, {"dexMax", worn.value("dexMax")}};
    const bool wearing = !armorData.isEmpty();
    const bool shield = equipment.value("shield").isObject();
    QJsonArray armorProf = classProficiencies(c, "armor");
    for (const QJsonValue &v : species.value("armor").toArray())
        armorProf.append(v);
    for (const QJsonValue &v : build.value("armor").toArray())
        armorProf.append(v);
    for (const QJsonValue &v : featList(feats, rulesName, "armor"))
        armorProf.append(v);
    for (const QString &a : extraProfs(c, "armor"))
        armorProf.append(a.toLower());
    int ac = 0;
    if (wearing) {
        const QString type = armorData.value("type").toString();
        int dex = mod["dex"];
        if (type == "heavy")
            dex = 0;
        else if (type == "medium")
            dex = std::min(dex, std::max(armorData.value("dexMax").toInt(2), featSum(feats, rulesName, "dexMax")));
        const int magic = worn.value("magic").toInt();
        ac = armorData.value("base").toInt() + dex + magic;
        acParts.append(QJsonObject{{"part", "armor"}, {"name", armorData.value("name")},
                                   {"value", armorData.value("base").toInt() + magic}});
        if (dex != 0)
            acParts.append(QJsonObject{{"part", "dex"}, {"value", dex}});
        if (!listHas(armorProf, type))
            warnings.append(QStringLiteral("armor-untrained"));
        const int needs = armorData.value("strength").toInt();
        if (needs > 0 && abilities.value("str").toObject().value("score").toInt() < needs)
            warnings.append(QStringLiteral("armor-strength:%1").arg(needs));
        if (armorData.value("stealthDisadvantage").toBool())
            warnings.append(QStringLiteral("stealth-disadvantage"));
    } else {
        ac = 10 + mod["dex"];
        acParts.append(QJsonObject{{"part", "base"}, {"value", 10}});
        if (mod["dex"] != 0)
            acParts.append(QJsonObject{{"part", "dex"}, {"value", mod["dex"]}});
        QString extra;
        for (const QJsonValue &v : classesOf(c))
            if (extra.isEmpty())
                extra = classData(v.toObject().value("name").toString()).value("unarmored").toString();
        // A monk's Unarmored Defense ends with a shield; a barbarian's doesn't.
        if (!extra.isEmpty() && !(extra == "wis" && shield)) {
            ac += mod[extra];
            acParts.append(QJsonObject{{"part", "unarmored"}, {"ability", extra}, {"value", mod[extra]}});
        }
        if (!shield) {
            const int bracers = effectSum(effects, "unarmoredAc");
            if (bracers) {
                ac += bracers;
                acParts.append(QJsonObject{{"part", "items"}, {"value", bracers}});
            }
        }
    }
    if (shield) {
        const int value = 2 + equipment.value("shield").toObject().value("magic").toInt();
        ac += value;
        acParts.append(QJsonObject{{"part", "shield"}, {"value", value}});
        if (!listHas(armorProf, "shields"))
            warnings.append(QStringLiteral("shield-untrained"));
    }
    const int itemAc = effectSum(effects, "ac");
    if (itemAc) {
        ac += itemAc;
        acParts.append(QJsonObject{{"part", "items"}, {"value", itemAc}});
    }
    if (wearing && hasFeat(feats, "defense")) {
        ac += 1;
        acParts.append(QJsonObject{{"part", "style"}, {"name", "Defense"}, {"value", 1}});
    }
    const int otherAc = equipment.value("acBonus").toInt();
    if (otherAc) {
        ac += otherAc;
        acParts.append(QJsonObject{{"part", "other"}, {"value", otherAc}});
    }

    // Attacks: each weapon carried, then any other weapon the sheet itself
    // lists, then an unarmed strike.
    QJsonArray attacks;
    const QJsonArray weapons = equipment.value("weapons").toArray();
    const QList<QPair<QString, QString>> mastered = rulesName == "2024" ? masteriesOf(c) : QList<QPair<QString, QString>>{};
    auto masteryOf = [&](const QString &name, const QJsonObject &data) -> QString {
        if (rulesName != "2024")
            return {};
        for (const auto &[weapon, mastery] : mastered)
            if (weapon.compare(name, Qt::CaseInsensitive) == 0
                || weapon.compare(data.value("name").toString(), Qt::CaseInsensitive) == 0)
                return mastery;
        // Without a list of masteries (a character made here), every weapon
        // shows its own, as before.
        return mastered.isEmpty() ? data.value("mastery").toString() : QString();
    };
    QStringList named;
    // A Giff's Firearms Mastery: firearms lose Loading (never Reload).
    const bool ignoresLoading = c.value("build").toObject().value("ignoresLoading").toBool()
                                || c.value("stats").toObject().value("ignoresLoading").toBool();
    auto attackFor = [&](const QJsonObject &held, QJsonObject data, int index) -> QJsonObject {
        if (!data.contains("name"))
            data["name"] = held.value("name");
        const QStringList props = propertiesOf(data);
        const bool ranged = data.value("ranged").toBool();
        const bool thrown = hasProperty(props, "thrown");
        QString ability = ranged ? "dex" : "str";
        if (hasProperty(props, "finesse"))
            ability = mod["dex"] > mod["str"] ? "dex" : "str";
        const bool proficient = held.value("proficient").isBool() ? held.value("proficient").toBool()
                                                                    : proficientWith(c, data);
        const int magic = held.value("magic").toInt();
        int hit = mod[ability] + (proficient ? prof : 0) + magic + held.value("hitBonus").toInt() + bonusOf(c, "attack");
        if (ranged && hasFeat(feats, "archery"))
            hit += 2;
        int dmg = mod[ability] + magic + held.value("damageBonus").toInt() + bonusOf(c, "damage");
        if (!ranged && !hasProperty(props, "two-handed") && hasFeat(feats, "dueling"))
            dmg += 2;
        QStringList notes;
        const bool firearm = hasProperty(props, "firearm");
        for (const QString &p : props)
            notes << (p == "loading" && firearm && ignoresLoading ? QStringLiteral("Loading ignored") : capitalized(p));
        // A gun's load: "reload (15 shots)" in the Dungeon Master's Guide,
        // "reload 4" and "misfire 1" for the Gunslinger's.
        static const QRegularExpression reloadRe(QStringLiteral("^reload\\s*\\(?\\s*(\\d{1,3})"));
        static const QRegularExpression misfireRe(QStringLiteral("^misfire\\s*(\\d)"));
        int shots = 0, misfire = 0;
        for (const QString &p : props) {
            if (const auto m = reloadRe.match(p); m.hasMatch())
                shots = std::min(100, m.captured(1).toInt());
            if (const auto m = misfireRe.match(p); m.hasMatch())
                misfire = m.captured(1).toInt();
        }
        if (thrown && hasFeat(feats, "thrown weapon"))
            notes << QStringLiteral("+2 damage thrown");
        if (!ranged && (hasProperty(props, "two-handed") || hasProperty(props, "versatile"))
            && hasFeat(feats, "great weapon fighting"))
            notes << QStringLiteral("Great Weapon Fighting");
        if (!ranged && hasProperty(props, "light") && hasFeat(feats, "two-weapon fighting"))
            notes << QStringLiteral("Two-Weapon Fighting");
        const QString mastery = masteryOf(held.value("name").toString(), data);
        // First, so a sheet's narrow notes box never cuts it off.
        if (!mastery.isEmpty())
            notes.prepend(QStringLiteral("Mastery: ") + mastery);
        const QString type = data.value("type").toString();
        const QString name = held.value("name").toString() + (magic ? QStringLiteral(" +%1").arg(magic) : QString());
        named << held.value("name").toString().toLower() << data.value("name").toString().toLower() << name.toLower();
        QJsonObject attack{
            {"index", index}, {"name", name}, {"bonus", signedText(hit)},
            {"damage", (damageText(data.value("damage").toString(), dmg) + " " + type).trimmed()},
            {"notes", notes.join(", ")}, {"ability", ability}, {"proficient", proficient}, {"ranged", ranged},
            {"qty", std::max(1, held.value("qty").toInt(1))}};
        if (shots > 0)
            attack["shots"] = shots;
        if (misfire > 0)
            attack["misfire"] = misfire;
        if (hasProperty(props, "burst fire"))
            attack["burst"] = true;
        if (hasProperty(props, "ammunition"))
            attack["ammo"] = ammoKind(data.value("name").toString(), firearm);
        if (!mastery.isEmpty()) {
            attack["mastery"] = mastery;
            attack["masteryText"] = rules().value("masteries").toObject().value(mastery);
            // What Graze deals on a miss, and the save Topple asks for.
            attack["mod"] = mod[ability];
            if (mastery == "Topple")
                attack["dc"] = 8 + mod[ability] + prof;
        }
        return attack;
    };
    for (int i = 0; i < weapons.size(); ++i) {
        const QJsonObject held = weapons[i].toObject();
        QJsonObject data = held.value("custom").toObject();
        if (data.isEmpty())
            data = weapon(held.value("name").toString(), rulesName);
        if (data.isEmpty())
            continue;
        attacks.append(attackFor(held, data, i));
    }
    // Weapons mastered but not carried have no attack (nothing to roll with
    // a weapon left at home); they're listed so they can be carried.
    QJsonArray masteredOnly;
    for (const auto &[name, mastery] : mastered) {
        if (named.contains(name.toLower()))
            continue;
        const QJsonObject data = weapon(name, rulesName);
        masteredOnly.append(QJsonObject{{"name", data.isEmpty() ? name : data.value("name").toString()},
                                        {"mastery", mastery},
                                        {"masteryText", rules().value("masteries").toObject().value(mastery)},
                                        {"known", !data.isEmpty()}});
    }
    // The sheet's own weapon rows that nothing above covers (a magic or
    // homebrew weapon written on it by hand or by D&D Beyond), as the sheet
    // has them, so writing to the sheet never loses one. A weapon taken out
    // here is left out.
    QStringList dropped;
    for (const QJsonValue &v : equipment.value("dropped").toArray())
        dropped << v.toString().toLower();
    // Only a sheet's: without one, the stored weapons are this list itself.
    const QJsonArray sheetWeapons = c.value("pdf").toString().isEmpty() ? QJsonArray{} : stats.value("weapons").toArray();
    for (const QJsonValue &v : sheetWeapons) {
        const QJsonObject w = v.toObject();
        const QString name = w.value("name").toString().trimmed();
        if (name.isEmpty() || w.value("from").toString() == "app" || name.compare("Unarmed Strike", Qt::CaseInsensitive) == 0
            || named.contains(name.toLower()) || dropped.contains(name.toLower()))
            continue;
        named << name.toLower();
        QJsonObject attack{{"index", -3}, {"name", name.left(40)},
                           {"bonus", w.value("atk").isDouble() ? signedText(w.value("atk").toInt()) : QString()},
                           {"damage", w.value("damage").toString().left(40)}, {"notes", w.value("notes").toString().left(80)},
                           {"fromSheet", true}};
        const QString mastery = masteryOf(name, weapon(name, rulesName));
        if (!mastery.isEmpty()) {
            attack["mastery"] = mastery;
            attack["masteryText"] = rules().value("masteries").toObject().value(mastery);
        }
        attacks.append(attack);
    }
    {
        // Martial Arts lets a monk punch with Dexterity and a bigger die.
        int monkLevel = 0;
        for (const QJsonValue &v : classesOf(c))
            if (slug(v.toObject().value("name").toString()) == "monk")
                monkLevel = v.toObject().value("level").toInt();
        const bool monk = monkLevel > 0;
        const QString ability = monk && mod["dex"] > mod["str"] ? "dex" : "str";
        QString dice = "1";
        if (monk) {
            const int step = monkLevel >= 17 ? 3 : monkLevel >= 11 ? 2 : monkLevel >= 5 ? 1 : 0;
            dice = (rulesName == "2024" ? QStringList{"1d6", "1d8", "1d10", "1d12"}
                                        : QStringList{"1d4", "1d6", "1d8", "1d10"})[step];
        }
        // Unarmed Fighting: a d6, or a d8 with nothing in hand.
        QString unarmedNote;
        if (hasFeat(feats, "unarmed fighting")) {
            const bool empty = weapons.isEmpty() && !shield;
            const QString styled = empty ? QStringLiteral("1d8") : QStringLiteral("1d6");
            if (dice == "1" || dice.mid(2).toInt() < styled.mid(2).toInt())
                dice = styled;
            if (!empty)
                unarmedNote = QStringLiteral("1d8 with no weapon or shield in hand");
        }
        attacks.append(QJsonObject{{"index", -1}, {"name", QStringLiteral("Unarmed Strike")},
                                   {"bonus", signedText(mod[ability] + prof + bonusOf(c, "attack"))},
                                   {"damage", damageText(dice, mod[ability] + bonusOf(c, "damage")) + " bludgeoning"},
                                   {"notes", unarmedNote}, {"ability", ability}, {"proficient", true},
                                   {"ranged", false}});
    }

    // What the character carries, as the sheet's inventory, and its weight.
    QJsonArray items;
    double weight = 0;
    auto carry = [&](const QString &name, int qty, double each) {
        for (int i = 0; i < items.size(); ++i) {
            QJsonObject item = items[i].toObject();
            if (item.value("name").toString() == name) {
                item["qty"] = item.value("qty").toInt() + qty;
                items[i] = item;
                weight += qty * each;
                return;
            }
        }
        items.append(QJsonObject{{"name", name}, {"qty", qty}, {"weight", each}});
        weight += qty * each;
    };
    for (const QJsonValue &v : weapons) {
        const QJsonObject held = v.toObject();
        QJsonObject data = held.value("custom").toObject();
        if (data.isEmpty())
            data = weapon(held.value("name").toString(), rulesName);
        const int magic = held.value("magic").toInt();
        carry(held.value("name").toString() + (magic ? QStringLiteral(" +%1").arg(magic) : QString()),
              std::max(1, held.value("qty").toInt(1)), data.value("weight").toDouble());
    }
    if (wearing) {
        const int magic = worn.value("magic").toInt();
        carry(armorData.value("name").toString() + (magic ? QStringLiteral(" +%1").arg(magic) : QString()), 1,
              armorData.value("weight").toDouble(worn.value("weight").toDouble()));
    }
    if (shield) {
        const int magic = equipment.value("shield").toObject().value("magic").toInt();
        carry(QStringLiteral("Shield") + (magic ? QStringLiteral(" +%1").arg(magic) : QString()), 1, 6);
    }
    for (const QJsonValue &v : equipment.value("items").toArray()) {
        const QJsonObject item = v.toObject();
        carry(item.value("name").toString(), std::max(0, item.value("qty").toInt(1)), item.value("weight").toDouble());
    }
    QJsonArray attuned;
    for (const QJsonValue &v : equipment.value("magic").toArray()) {
        const QJsonObject item = v.toObject();
        carry(item.value("name").toString(), 1, magicItem(item.value("name").toString()).value("weight").toDouble());
        if (item.value("attuned").toBool())
            attuned.append(item.value("name"));
    }
    if (attuned.size() > 3)
        warnings.append(QStringLiteral("attunement-full"));
    const QJsonObject coins = equipment.value("coins").toObject();
    int coinCount = 0;
    for (const char *k : {"cp", "sp", "ep", "gp", "pp"})
        coinCount += std::max(0, coins.value(k).toInt());
    weight += coinCount / 50.0;
    weight = std::round(weight * 100) / 100;
    // A trait like the Giff's Hippo Build, from the builder or the sheet.
    const bool larger = build.value("carryLarger").toBool() || stats.value("carryLarger").toBool()
                        || species.value("size").toString() == "Large";
    const int capacity = abilities.value("str").toObject().value("score").toInt() * 15 * (larger ? 2 : 1);
    if (weight > capacity)
        warnings.append(QStringLiteral("over-capacity"));

    // Speed: the builder's number, or the sheet's text.
    QString speed = stats.value("speed").toString();
    if (build.value("speed").isDouble() || (!fromSheet && bonusOf(c, "speed") != 0)) {
        static const QRegularExpression number("\\d+");
        const auto found = number.match(speed);
        int feet = build.value("speed").isDouble() ? build.value("speed").toInt()
                                                    : found.hasMatch() ? found.captured().toInt() : 30;
        feet = std::max(0, feet + featSum(feats, rulesName, "speed") + bonusOf(c, "speed"));
        if (wearing && armorData.value("strength").toInt() > abilities.value("str").toObject().value("score").toInt())
            feet -= 10;
        speed = QStringLiteral("%1 ft.").arg(feet);
    }

    QJsonValue spellcasting;
    QJsonArray castings;
    for (const QJsonValue &v : classesOf(c)) {
        const QString castWith = spellAbility(asClass(c, v.toObject()));
        if (castWith.isEmpty())
            continue;
        const QJsonObject one{
            {"class", v.toObject().value("name")}, {"ability", castWith.toUpper()},
            {"dc", 8 + prof + mod[castWith] + effectSum(effects, "spellDc") + bonusOf(c, "spellDc")},
            {"attack", prof + mod[castWith] + effectSum(effects, "spellAttack") + bonusOf(c, "spellAttack")}};
        if (castings.isEmpty())
            spellcasting = one;
        castings.append(one);
    }

    // Proficiencies and features as text, for characters Character Keeper built.
    QString proficiencies;
    if (!build.isEmpty() && build.contains("skills")) {
        QStringList armorText, weaponText;
        for (const QJsonValue &v : armorProf)
            armorText << capitalized(v.toString()) + (v.toString() == "shields" ? "" : " armor");
        QJsonArray granted = classProficiencies(c, "weapons");
        for (const QJsonValue &v : species.value("weapons").toArray())
            granted.append(v);
        for (const QJsonValue &v : build.value("weapons").toArray())
            granted.append(v);
        for (const QJsonValue &v : featList(feats, rulesName, "weapons"))
            granted.append(v);
        for (const QString &w : extraProfs(c, "weapon"))
            granted.append(w.toLower());
        for (const QJsonValue &v : granted) {
            QString w = v.toString();
            if (w.contains(':'))
                w = QStringLiteral("Martial weapons with the %1 property").arg(capitalized(w.section(':', 1)));
            else if (w == "simple" || w == "martial" || w == "firearms")
                w = capitalized(w) + (w == "firearms" ? "" : " weapons");
            weaponText << w;
        }
        weaponText.removeDuplicates();
        armorText.removeDuplicates();
        proficiencies = QStringLiteral("=== ARMOR ===\n%1\n\n=== WEAPONS ===\n%2")
                            .arg(armorText.isEmpty() ? QStringLiteral("None") : armorText.join(", "),
                                 weaponText.join(", "));
        QStringList tools, languages;
        if (!build.value("tools").toString().isEmpty())
            tools << build.value("tools").toString();
        tools << extraProfs(c, "tool");
        if (!build.value("languages").toString().isEmpty())
            languages << build.value("languages").toString();
        languages << extraProfs(c, "language");
        if (!tools.isEmpty())
            proficiencies += "\n\n=== TOOLS ===\n" + tools.join(", ");
        if (!languages.isEmpty())
            proficiencies += "\n\n=== LANGUAGES ===\n" + languages.join(", ");
    }
    QString features;
    {
        QStringList lines;
        for (const QJsonValue &v : build.value("features").toArray())
            lines << "* " + v.toString();
        for (const QJsonValue &v : arrayOf(objectOf(c, "extras"), "traits")) {
            if (!v.isObject()) {
                lines << "* " + v.toString();
                continue;
            }
            const QJsonObject t = v.toObject();
            lines << "* " + t.value("name").toString()
                         + (t.value("uses").toString().isEmpty() ? QString() : " (" + t.value("uses").toString() + ")");
            if (!t.value("text").toString().isEmpty())
                lines << t.value("text").toString();
        }
        const QString sub = objectOf(c, "subclass").value("name").toString();
        if (!sub.isEmpty())
            lines << "* Subclass: " + sub;
        QStringList featList;
        for (const QJsonValue &v : arrayOf(c, "feats"))
            featList << (v.isObject() ? v.toObject().value("name").toString() : v.toString());
        for (const QJsonValue &v : build.value("feats").toArray())
            featList << v.toString();
        for (const QString &f : featList)
            if (!f.isEmpty())
                lines << "* Feat: " + f;
        if (!lines.isEmpty() && build.contains("skills"))
            features = lines.join("\n");
    }

    const QJsonObject hp = objectOf(c, "hp");
    // Hit dice from every class, largest first. Spent ones are taken as the
    // largest (as players spend them), so what's left is the smaller rest.
    QList<int> allDice;
    QMap<int, int> diceCount;
    for (const QJsonValue &v : classesOf(c)) {
        const int die = classData(v.toObject().value("name").toString()).value("hitDie").toInt();
        if (die <= 0)
            continue;
        for (int i = 0; i < v.toObject().value("level").toInt(); ++i)
            allDice << die;
        diceCount[die] += v.toObject().value("level").toInt();
    }
    std::sort(allDice.begin(), allDice.end(), std::greater<int>());
    const int spentDice = std::min(hitDiceUsed(c), int(allDice.size()));
    QJsonArray diceLeft;
    for (int i = spentDice; i < allDice.size(); ++i)
        diceLeft.append(allDice[i]);
    const int hitDie = diceLeft.isEmpty() ? (allDice.isEmpty() ? 0 : allDice.first()) : diceLeft.first().toInt();
    QStringList dieNames, diceTotal;
    for (auto it = diceCount.constEnd(); it != diceCount.constBegin();) {
        --it;
        dieNames << QStringLiteral("d%1").arg(it.key());
        diceTotal << QStringLiteral("%1d%2").arg(it.value()).arg(it.key());
    }
    QString race = build.value("species").toString();
    const bool milestone = c.value("milestone").toBool();
    // Fighting styles, with what they do; one still to choose is a warning
    // for a character without a sheet, whose sheet would say.
    QJsonArray styleList;
    const QStringList styles = stylesOf(c);
    const QStringList sheetStyleNames = [&] {
        QStringList out;
        for (const QJsonValue &v : build.value("sheetStyles").toArray())
            out << knownStyle(v.toString());
        return out;
    }();
    for (const QString &name : styles)
        styleList.append(QJsonObject{{"name", name}, {"text", styleText(name, rulesName)},
                                     {"sheet", sheetStyleNames.contains(name)}});
    if (c.value("pdf").toString().isEmpty() && styles.size() < styleCount(c))
        warnings.append(QStringLiteral("style-choose"));

    return QJsonObject{
        {"name", c.value("name")},
        {"className", className},
        {"classLevel", multiclassed(c) ? classText(c) : QStringLiteral("%1 %2").arg(className).arg(level).trimmed()},
        {"classes", classesOf(c)},
        {"castings", castings},
        {"background", build.value("background")},
        {"race", race},
        {"alignment", build.value("alignment")},
        {"player", build.value("player")},
        {"xp", milestone ? QStringLiteral("Milestone") : QString::number(c.value("xp").toInt())},
        {"level", level},
        {"rules", rulesName},
        {"prof", prof},
        {"abilities", abilities},
        {"saves", saves},
        {"skills", skills},
        {"passive", passive},
        {"initiative", initiative},
        {"ac", ac},
        {"acParts", acParts},
        {"armorWorn", wearing ? armorData.value("name") : QJsonValue()},
        {"speed", speed},
        {"hpMax", hp.contains("max") ? hp.value("max") : QJsonValue()},
        {"hpCurrent", hp.contains("current") ? hp.value("current") : QJsonValue()},
        {"hitDice", dieNames.join(", ")},
        {"hitDiceTotal", diceTotal.join(" + ")},
        {"hitDie", hitDie},
        {"hitDiceList", diceLeft},
        {"hitDiceLeft", int(allDice.size()) - spentDice},
        {"resources", resources(c, mod)},
        {"attacks", attacks},
        {"masteredNotCarried", masteredOnly},
        {"coins", QJsonObject{{"cp", coins.value("cp").toInt()}, {"sp", coins.value("sp").toInt()},
                              {"ep", coins.value("ep").toInt()}, {"gp", coins.value("gp").toInt()},
                              {"pp", coins.value("pp").toInt()}}},
        {"items", items},
        {"attuned", attuned},
        {"weightCarried", weight},
        {"capacity", capacity},
        {"pushDragLift", capacity * 2},
        {"proficiencies", proficiencies},
        {"features", features},
        {"spellcasting", spellcasting},
        {"slots", build.value("slots")},
        {"spellSlots", spellSlots(c)},
        {"spells", build.value("spells")},
        {"warnings", warnings},
        {"styles", styleList},
        {"styleOptions", styleOptions(c)},
        {"styleCount", styleCount(c)},
    };
}

QJsonObject forPlugin(const QJsonObject &d) {
    QJsonObject abilities, saves, skills;
    const QJsonObject dAbilities = d.value("abilities").toObject();
    for (auto it = dAbilities.begin(); it != dAbilities.end(); ++it) {
        const QJsonObject a = it.value().toObject();
        abilities[it.key()] = QJsonObject{{"score", a.value("score")}, {"mod", a.value("mod")}};
    }
    const QJsonObject dSaves = d.value("saves").toObject();
    for (auto it = dSaves.begin(); it != dSaves.end(); ++it) {
        const QJsonObject s = it.value().toObject();
        saves[it.key()] = QJsonObject{{"value", s.value("value")}, {"prof", s.value("prof")}};
    }
    const QJsonObject dSkills = d.value("skills").toObject();
    for (auto it = dSkills.begin(); it != dSkills.end(); ++it) {
        const QJsonObject s = it.value().toObject();
        skills[it.key()] = QJsonObject{{"value", s.value("value")}, {"prof", s.value("prof")}};
    }
    // The plugin shows twelve; the unarmed strike comes last, so it's the
    // one left out when there are more.
    QJsonArray weapons;
    for (const QJsonValue &v : d.value("attacks").toArray()) {
        if (weapons.size() >= 12)
            break;
        const QJsonObject a = v.toObject();
        QJsonObject w{{"name", a.value("name").toString().left(40)},
                      {"atk", a.value("bonus").toString().toInt()},
                      {"damage", a.value("damage").toString().left(40)}};
        if (!a.value("notes").toString().isEmpty())
            w["notes"] = a.value("notes").toString().left(80);
        // A gun's load and what it fires, for the plugin to count.
        for (const char *key : {"shots", "misfire", "burst", "ammo"})
            if (a.contains(key))
                w[key] = a.value(key);
        if (!a.value("mastery").toString().isEmpty()) {
            w["mastery"] = a.value("mastery");
            if (a.contains("mod"))
                w["mod"] = a.value("mod");
            if (a.contains("dc"))
                w["dc"] = a.value("dc");
        }
        weapons.append(w);
    }
    const QJsonObject spells = d.value("spellcasting").toObject();
    QJsonObject out{{"level", d.value("level")},
                    {"abilities", abilities},
                    {"saves", saves},
                    {"skills", skills},
                    {"weapons", weapons},
                    {"initiative", d.value("initiative")},
                    {"ac", d.value("ac")},
                    {"passive", d.value("passive")},
                    {"speed", d.value("speed").toString().left(30)}};
    if (!spells.isEmpty()) {
        out["spellAtk"] = spells.value("attack");
        out["spellDc"] = spells.value("dc");
    }
    // With several casting classes, each one's.
    const QJsonArray castings = d.value("castings").toArray();
    if (castings.size() > 1) {
        QJsonArray list;
        for (const QJsonValue &v : castings)
            list.append(QJsonObject{{"class", v.toObject().value("class")}, {"dc", v.toObject().value("dc")},
                                    {"attack", v.toObject().value("attack")}});
        out["castings"] = list;
    }
    return out;
}

}  // namespace Character
