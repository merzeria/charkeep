// Death saves and conditions, kept with the rest of what happens at the
// table in extras.table, which the bar plugin passes through and uses too:
//   deathSaves  {"success": 1, "fail": 2}   (only while at 0 hit points)
//   conditions  ["Poisoned", "Prone"]
//   exhaustion  2

#include "backend.h"
#include "character.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QRandomGenerator>
#include <algorithm>

namespace {

QJsonObject tableIn(const QJsonObject &o) {
    return o.value("extras").toObject().value("table").toObject();
}

void putTable(QJsonObject &o, const QJsonObject &table) {
    QJsonObject extras = o.value("extras").toObject();
    extras["table"] = table;
    o["extras"] = extras;
}

// The name as the rules write it, or "" for one they don't have.
QString knownCondition(const QString &name) {
    for (const QJsonValue &v : Character::rules().value("conditions").toArray()) {
        const QString known = v.toObject().value("name").toString();
        if (known.compare(name.trimmed(), Qt::CaseInsensitive) == 0)
            return known;
    }
    return {};
}

} // namespace

QVariantMap Backend::rollDeathSave(int roll) {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling || c.value("hp").toMap().value("max").toInt() <= 0
        || c.value("hp").toMap().value("current").toInt() > 0)
        return {};
    const QJsonObject saves = c.value("extras").toMap().value("table").toMap().value("deathSaves").toJsonObject();
    if (saves.value("success").toInt() >= 3 || saves.value("fail").toInt() >= 3)
        return {};
    const int d20 = roll >= 1 && roll <= 20 ? roll : int(QRandomGenerator::global()->bounded(1, 21));
    QString outcome;
    int successes = 0;
    int failures = 0;
    const bool saved = saveCharacter(c.value("id").toString(), [&](QJsonObject &o) {
        QJsonObject table = tableIn(o);
        QJsonObject now = table.value("deathSaves").toObject();
        successes = now.value("success").toInt();
        failures = now.value("fail").toInt();
        if (d20 == 20) {
            // Back with 1 hit point, and the saves start over.
            outcome = QStringLiteral("revived");
            QJsonObject hp = o.value("hp").toObject();
            hp["current"] = 1;
            o["hp"] = hp;
            table.remove("deathSaves");
            successes = failures = 0;
        } else {
            if (d20 == 1) {
                outcome = QStringLiteral("two");
                failures = std::min(3, failures + 2);
            } else if (d20 >= 10) {
                outcome = QStringLiteral("success");
                successes = std::min(3, successes + 1);
            } else {
                outcome = QStringLiteral("failure");
                failures = std::min(3, failures + 1);
            }
            table["deathSaves"] = QJsonObject{{"success", successes}, {"fail", failures}};
        }
        putTable(o, table);
    });
    if (!saved)
        return {};
    load();
    if (outcome == "revived")
        queueSheetWrite(c.value("id").toString(), true);
    return {{"roll", d20},          {"outcome", outcome},        {"successes", successes},
            {"failures", failures}, {"stable", successes >= 3}, {"dead", failures >= 3}};
}

void Backend::markDeathSave(bool success, int count) {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling || count == 0)
        return;
    if (saveCharacter(c.value("id").toString(), [&](QJsonObject &o) {
            QJsonObject table = tableIn(o);
            QJsonObject saves = table.value("deathSaves").toObject();
            const char *key = success ? "success" : "fail";
            saves[key] = std::clamp(saves.value(key).toInt() + count, 0, 3);
            if (saves.value("success").toInt() == 0 && saves.value("fail").toInt() == 0)
                table.remove("deathSaves");
            else
                table["deathSaves"] = saves;
            putTable(o, table);
        }))
        load();
}

void Backend::toggleCondition(const QString &name, const QString &who) {
    const QVariantMap c = characterWithId(who);
    const QString known = knownCondition(name);
    if (c.isEmpty() || (m_leveling && c.value("id") == character().value("id")) || known.isEmpty())
        return;
    if (saveCharacter(c.value("id").toString(), [&](QJsonObject &o) {
            QJsonObject table = tableIn(o);
            QJsonArray list;
            bool had = false;
            for (const QJsonValue &v : table.value("conditions").toArray()) {
                if (v.toString().compare(known, Qt::CaseInsensitive) == 0)
                    had = true;
                else if (!knownCondition(v.toString()).isEmpty())
                    list.append(v);
            }
            if (!had)
                list.append(known);
            if (list.isEmpty())
                table.remove("conditions");
            else
                table["conditions"] = list;
            putTable(o, table);
        }))
        load();
}

void Backend::setExhaustion(int level) {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling)
        return;
    const int n = std::clamp(level, 0, 6);
    if (saveCharacter(c.value("id").toString(), [&](QJsonObject &o) {
            QJsonObject table = tableIn(o);
            if (n > 0)
                table["exhaustion"] = n;
            else
                table.remove("exhaustion");
            putTable(o, table);
        }))
        load();
}

void Backend::setConcentration(const QString &spell, const QString &who) {
    const QVariantMap c = characterWithId(who.isEmpty() ? character().value("id").toString() : who);
    if (c.isEmpty() || (m_leveling && c.value("id") == character().value("id")))
        return;
    static const QRegularExpression control("[\\x00-\\x1f\\x7f]+");
    const QString text = QString(spell).replace(control, " ").simplified().left(60);
    if (c.value("extras").toMap().value("table").toMap().value("concentration").toString() == text)
        return;
    if (saveCharacter(c.value("id").toString(), [&](QJsonObject &o) {
            QJsonObject table = tableIn(o);
            if (text.isEmpty())
                table.remove("concentration");
            else
                table["concentration"] = text;
            putTable(o, table);
        }))
        load();
}
