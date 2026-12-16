// Spell slots: how many of each level a character has, from their class and
// level, and how many are used. Kept, like the resources, in extras.table,
// which the bar plugin passes through untouched:
//   extras.table.slotsUsed  {"1": 2, "3": 1}
//   extras.table.pactUsed   1
// A warlock's Pact Magic slots are all of one level and come back on a short
// rest; everyone else's come back on a long one.

#include "character.h"

#include <algorithm>

namespace Character {

namespace {

// The slots a full caster has at each level, 1st to 9th; half and third
// casters use the row for their level divided, rounded up.
constexpr int kFull[20][9] = {
    {2, 0, 0, 0, 0, 0, 0, 0, 0}, {3, 0, 0, 0, 0, 0, 0, 0, 0}, {4, 2, 0, 0, 0, 0, 0, 0, 0},
    {4, 3, 0, 0, 0, 0, 0, 0, 0}, {4, 3, 2, 0, 0, 0, 0, 0, 0}, {4, 3, 3, 0, 0, 0, 0, 0, 0},
    {4, 3, 3, 1, 0, 0, 0, 0, 0}, {4, 3, 3, 2, 0, 0, 0, 0, 0}, {4, 3, 3, 3, 1, 0, 0, 0, 0},
    {4, 3, 3, 3, 2, 0, 0, 0, 0}, {4, 3, 3, 3, 2, 1, 0, 0, 0}, {4, 3, 3, 3, 2, 1, 0, 0, 0},
    {4, 3, 3, 3, 2, 1, 1, 0, 0}, {4, 3, 3, 3, 2, 1, 1, 0, 0}, {4, 3, 3, 3, 2, 1, 1, 1, 0},
    {4, 3, 3, 3, 2, 1, 1, 1, 0}, {4, 3, 3, 3, 2, 1, 1, 1, 1}, {4, 3, 3, 3, 3, 1, 1, 1, 1},
    {4, 3, 3, 3, 3, 2, 1, 1, 1}, {4, 3, 3, 3, 3, 2, 2, 1, 1},
};

bool isThirdCaster(const QJsonObject &c) {
    const QString sub = c.value("subclass").toObject().value("name").toString();
    return sub.compare("Eldritch Knight", Qt::CaseInsensitive) == 0
           || sub.compare("Arcane Trickster", Qt::CaseInsensitive) == 0;
}

// The row of the full caster's table the character uses; 0 for none.
int casterLevel(const QJsonObject &c) {
    const QString cls = slug(c.value("className").toString());
    const int level = levelOf(c);
    if (cls == "bard" || cls == "cleric" || cls == "druid" || cls == "sorcerer" || cls == "wizard")
        return level;
    if (cls == "artificer")
        return (level + 1) / 2;
    if (cls == "paladin" || cls == "ranger") {
        // The 2014 rules give them slots from 2nd level, the 2024 ones from 1st.
        if (rulesOf(c) != "2024" && level < 2)
            return 0;
        return (level + 1) / 2;
    }
    if ((cls == "fighter" || cls == "rogue") && isThirdCaster(c) && level >= 3)
        return (level + 2) / 3;
    return 0;
}

// With several classes, the Player's Handbook's multiclass caster level:
// all of a full caster's levels, half a paladin's or ranger's (rounded down),
// half an artificer's (rounded up), a third of an Eldritch Knight's or
// Arcane Trickster's. One class alone keeps its own table.
int multiclassCasterLevel(const QJsonObject &c) {
    const QJsonArray list = classesOf(c);
    if (list.size() < 2)
        return casterLevel(c);
    int sum = 0;
    for (const QJsonValue &v : list) {
        const QJsonObject one = asClass(c, v.toObject());
        const QString cls = slug(v.toObject().value("name").toString());
        const int level = v.toObject().value("level").toInt();
        if (cls == "bard" || cls == "cleric" || cls == "druid" || cls == "sorcerer" || cls == "wizard")
            sum += level;
        else if (cls == "artificer")
            sum += (level + 1) / 2;
        else if (cls == "paladin" || cls == "ranger")
            sum += level / 2;
        else if ((cls == "fighter" || cls == "rogue") && isThirdCaster(one))
            sum += level / 3;
    }
    return sum;
}

} // namespace

bool preparesSpells(const QJsonObject &c) {
    for (const QJsonValue &v : classesOf(c)) {
        const QString cls = slug(v.toObject().value("name").toString());
        if (cls == "cleric" || cls == "druid" || cls == "wizard" || cls == "paladin" || cls == "artificer")
            return true;
    }
    return false;
}

QJsonObject spellSlots(const QJsonObject &c) {
    const QJsonObject table = c.value("extras").toObject().value("table").toObject();
    const QJsonObject used = table.value("slotsUsed").toObject();
    QJsonArray levels;
    const int row = std::clamp(multiclassCasterLevel(c), 0, 20);
    for (int i = 0; row > 0 && i < 9; ++i) {
        const int max = kFull[row - 1][i];
        if (max <= 0)
            continue;
        const int spent = std::clamp(used.value(QString::number(i + 1)).toInt(), 0, max);
        levels.append(QJsonObject{{"level", i + 1}, {"max", max}, {"used", spent}, {"left", max - spent}});
    }
    QJsonValue pact;
    int warlockLevel = 0;
    for (const QJsonValue &v : classesOf(c))
        if (slug(v.toObject().value("name").toString()) == "warlock")
            warlockLevel = v.toObject().value("level").toInt();
    if (warlockLevel > 0) {
        const int level = warlockLevel;
        const int max = level >= 17 ? 4 : level >= 11 ? 3 : level >= 2 ? 2 : 1;
        const int spent = std::clamp(table.value("pactUsed").toInt(), 0, max);
        pact = QJsonObject{{"level", std::min(5, (level + 1) / 2)}, {"max", max}, {"used", spent}, {"left", max - spent}};
    }
    return QJsonObject{{"slots", levels}, {"pact", pact}, {"prepares", preparesSpells(c)}};
}

} // namespace Character
