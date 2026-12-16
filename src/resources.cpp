// Class resources (Second Wind, Rage, Grit) and hit dice: how many a
// character has at their level, and how many are used. What's used is kept
// in extras.table, which the bar plugin passes through untouched:
//   extras.table.used         {"Second Wind": 1}
//   extras.table.custom       [{"name": "Luck", "max": 3, "recharge": "long"}]
//   extras.table.hitDiceUsed  2

#include "character.h"

#include <QJsonArray>
#include <algorithm>

namespace Character {

namespace {

QJsonObject tableOf(const QJsonObject &c) {
    return c.value("extras").toObject().value("table").toObject();
}

bool sameName(const QString &a, const QString &b) {
    return a.compare(b, Qt::CaseInsensitive) == 0;
}

} // namespace

QJsonObject knownResource(const QString &name, const QString &rulesName) {
    QJsonObject fallback;
    for (const QJsonValue &v : rules().value("resources").toArray()) {
        const QJsonObject r = v.toObject();
        if (!sameName(r.value("name").toString(), name))
            continue;
        const QString edition = r.value("rules").toString();
        if (edition == rulesName)
            return r;
        if (edition == "both" || fallback.isEmpty())
            fallback = r;
    }
    return fallback;
}

int resourceMax(const QJsonObject &r, int level, const QHash<QString, int> &mod) {
    if (level < r.value("from").toInt(1))
        return 0;
    if (r.contains("uses")) {
        int uses = 0;
        for (const QJsonValue &step : r.value("uses").toArray())
            if (level >= step.toArray().at(0).toInt())
                uses = step.toArray().at(1).toInt();
        return uses;
    }
    if (r.contains("ability"))
        return std::max(1, mod.value(r.value("ability").toString()) + r.value("plus").toInt());
    if (r.contains("times"))
        return level * r.value("times").toInt();
    return std::max(0, r.value("max").toInt());
}

QString resourceRecharge(const QJsonObject &r, int level) {
    if (r.contains("shortFrom") && level >= r.value("shortFrom").toInt())
        return QStringLiteral("short");
    const QString recharge = r.value("recharge").toString();
    return recharge == "short" || recharge == "shortOne" ? recharge : QStringLiteral("long");
}

QJsonArray resources(const QJsonObject &c, const QHash<QString, int> &mod) {
    const QString rulesName = rulesOf(c);
    const QJsonArray classes = classesOf(c);
    int level = levelOf(c);
    const QJsonObject table = tableOf(c);
    const QJsonObject used = table.value("used").toObject();

    QJsonArray out;
    QStringList seen;
    auto add = [&](const QJsonObject &r, bool custom) {
        const QString name = r.value("name").toString();
        const int max = resourceMax(r, level, mod);
        if (name.isEmpty() || max <= 0 || seen.contains(name.toLower()))
            return;
        seen << name.toLower();
        const int spent = std::clamp(used.value(name).toInt(), 0, max);
        out.append(QJsonObject{{"name", name},           {"max", max},
                               {"used", spent},          {"left", max - spent},
                               {"recharge", resourceRecharge(r, level)}, {"custom", custom}});
    };
    // Each class's, at that class's level.
    for (const QJsonValue &entry : classes) {
        const QString cls = slug(entry.toObject().value("name").toString());
        const QString subclass = entry.toObject().value("subclass").toObject().value("name").toString();
        level = entry.toObject().value("level").toInt();
        for (const QJsonValue &v : rules().value("resources").toArray()) {
            const QJsonObject r = v.toObject();
            const QString edition = r.value("rules").toString();
            if (edition != "both" && edition != rulesName)
                continue;
            if ((r.contains("class") && r.value("class").toString() == cls)
                || (r.contains("subclass") && !subclass.isEmpty() && sameName(r.value("subclass").toString(), subclass)))
                add(r, false);
        }
    }
    level = levelOf(c);
    // Added by hand: a known one (Grit for a Gunslinger the app doesn't know
    // is one) follows its rule; any other keeps the numbers it was given.
    for (const QJsonValue &v : table.value("custom").toArray()) {
        const QJsonObject own = v.toObject();
        const QJsonObject known = knownResource(own.value("name").toString(), rulesName);
        if (!known.isEmpty() && !own.contains("max")) {
            QJsonObject r = known;
            r.remove("from");
            add(r, true);
        } else {
            add(QJsonObject{{"name", own.value("name").toString().left(40)},
                            {"max", std::clamp(own.value("max").toInt(), 1, 99)},
                            {"recharge", own.value("recharge").toString()}},
                true);
        }
    }
    return out;
}

int hitDiceUsed(const QJsonObject &c) {
    return std::clamp(tableOf(c).value("hitDiceUsed").toInt(), 0, levelOf(c));
}

} // namespace Character
