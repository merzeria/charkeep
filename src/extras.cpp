// What a player adds by hand beyond the rules Omasheet knows: bonuses from
// homebrew, feats, proficiencies, and a species' or a magic item's traits.

#include "backend.h"
#include "character.h"

#include <QJsonArray>
#include <QJsonObject>

namespace {

constexpr int kMaxExtras = 100;

const QStringList kBonusKeys{"initiative", "speed", "attack", "damage", "saves", "spellDc", "spellAttack", "passive"};
const QStringList kProfTypes{"skill", "expertise", "save", "armor", "weapon", "tool", "language"};
const QStringList kSkills{"acrobatics", "animalHandling", "arcana", "athletics", "deception", "history",
                          "insight", "intimidation", "investigation", "medicine", "nature", "perception",
                          "performance", "persuasion", "religion", "sleightOfHand", "stealth", "survival"};
const QStringList kAbilities{"str", "dex", "con", "int", "wis", "cha"};
const QStringList kArmor{"light", "medium", "heavy", "shields"};

QString clean(const QString &text, int length = 80) {
    QString out = text.simplified();
    out.remove(QChar(0));
    return out.left(length);
}

// The hit points a feat such as Tough adds at the character's level, or
// takes away when it goes.
void toughness(QJsonObject &c, const QString &feat, int sign) {
    if (!c.value("pdf").toString().isEmpty())
        return;
    const int per = Character::hpPerLevelOfFeat(feat, Character::rulesOf(c));
    QJsonObject hp = c.value("hp").toObject();
    if (per == 0 || hp.value("max").toInt() <= 0)
        return;
    const int change = sign * per * Character::levelOf(c);
    hp["max"] = std::max(1, hp.value("max").toInt() + change);
    hp["current"] = qBound(0, hp.value("current").toInt() + change, hp.value("max").toInt());
    c["hp"] = hp;
}

}  // namespace

void Backend::changeBonus(const QString &key, int amount) {
    if (key == "ac") {
        changeAcBonus(amount);
        return;
    }
    if (key == "hp") {
        // The maximum itself, which the bar panel's hit points follow.
        editEquipment([&](QJsonObject &, QJsonObject &c) {
            if (!c.value("pdf").toString().isEmpty())
                return false;
            QJsonObject hp = c.value("hp").toObject();
            const int max = hp.value("max").toInt();
            const int now = qBound(1, max + amount, 999);
            if (max <= 0 || now == max)
                return false;
            hp["max"] = now;
            hp["current"] = qBound(0, hp.value("current").toInt() + now - max, now);
            c["hp"] = hp;
            return true;
        });
        return;
    }
    if (!kBonusKeys.contains(key))
        return;
    editEquipment([&](QJsonObject &, QJsonObject &c) {
        QJsonObject extras = c.value("extras").toObject();
        QJsonObject bonuses = extras.value("bonuses").toObject();
        const int step = key == "speed" ? 5 : 1;
        const int low = key == "speed" ? -60 : -20, high = key == "speed" ? 120 : 20;
        const int now = qBound(low, bonuses.value(key).toInt() + amount * step, high);
        if (now == bonuses.value(key).toInt())
            return false;
        if (now == 0)
            bonuses.remove(key);
        else
            bonuses[key] = now;
        extras["bonuses"] = bonuses;
        c["extras"] = extras;
        return true;
    });
}

void Backend::addExtra(const QVariantMap &entry) {
    const QString kind = entry.value("kind").toString();
    // Feats as the bar plugin keeps them: 60 characters, each once.
    QString name = clean(entry.value("name").toString(), kind == "trait" ? 200 : kind == "feat" ? 60 : 80);
    if (name.isEmpty())
        return;
    // Proficiencies the rules count are kept by their key.
    if (kind == "skill" || kind == "expertise") {
        if (!kSkills.contains(name))
            return;
    } else if (kind == "save") {
        if (!kAbilities.contains(name))
            return;
    } else if (kind == "armor") {
        name = name.toLower();
        if (!kArmor.contains(name))
            return;
    }
    editEquipment([&](QJsonObject &, QJsonObject &c) {
        if (kind == "feat") {
            QJsonArray feats = c.value("feats").toArray();
            if (feats.size() >= 40 || feats.contains(name))
                return false;
            feats.append(name);
            c["feats"] = feats;
            toughness(c, name, +1);
            return true;
        }
        QJsonObject extras = c.value("extras").toObject();
        if (kind == "trait") {
            QJsonArray traits = extras.value("traits").toArray();
            if (traits.size() >= kMaxExtras || traits.contains(name))
                return false;
            traits.append(name);
            extras["traits"] = traits;
        } else if (kProfTypes.contains(kind)) {
            QJsonArray profs = extras.value("profs").toArray();
            if (profs.size() >= kMaxExtras)
                return false;
            for (const QJsonValue &v : profs)
                if (v.toObject().value("type").toString() == kind
                    && v.toObject().value("name").toString().compare(name, Qt::CaseInsensitive) == 0)
                    return false;
            profs.append(QJsonObject{{"type", kind}, {"name", name}});
            extras["profs"] = profs;
        } else {
            return false;
        }
        c["extras"] = extras;
        return true;
    });
}

void Backend::removeExtra(const QString &kind, int index) {
    editEquipment([&](QJsonObject &, QJsonObject &c) {
        if (kind == "feat") {
            // The level-up's and the hand-added feats first, then the
            // builder's (a background's origin feat).
            QJsonArray feats = c.value("feats").toArray();
            if (index >= 0 && index < feats.size()) {
                const QJsonValue gone = feats[index];
                feats.removeAt(index);
                c["feats"] = feats;
                toughness(c, gone.isObject() ? gone.toObject().value("name").toString() : gone.toString(), -1);
                return true;
            }
            QJsonObject build = c.value("build").toObject();
            QJsonArray more = build.value("feats").toArray();
            const int at = index - feats.size();
            if (at < 0 || at >= more.size())
                return false;
            const QString gone = more[at].toString();
            more.removeAt(at);
            build["feats"] = more;
            c["build"] = build;
            toughness(c, gone, -1);
            return true;
        }
        QJsonObject extras = c.value("extras").toObject();
        const QString key = kind == "trait" ? "traits" : "profs";
        QJsonArray list = extras.value(key).toArray();
        if (index < 0 || index >= list.size())
            return false;
        list.removeAt(index);
        extras[key] = list;
        c["extras"] = extras;
        return true;
    });
}
