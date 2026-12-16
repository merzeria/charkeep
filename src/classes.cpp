// Several classes on one character. The list lives in build.classes, which
// the bar plugin passes through untouched:
//   build.classes  [{"name": "Fighter", "level": 3, "subclass": {"name": "Champion"}},
//                   {"name": "Wizard", "level": 2}]
// The character's own className, subclass and level stay those of the first
// class and the total, so anything that knows only one class still works.
// When the total moved on without the list (the plugin's quick level-up),
// the first class takes the difference.

#include "character.h"

#include <QJsonArray>
#include <algorithm>

namespace Character {

QJsonArray classesOf(const QJsonObject &c) {
    const int total = levelOf(c);
    QJsonArray out;
    int sum = 0;
    for (const QJsonValue &v : c.value("build").toObject().value("classes").toArray()) {
        const QJsonObject e = v.toObject();
        const QString name = e.value("name").toString();
        const int level = std::clamp(e.value("level").toInt(), 1, 20);
        if (classData(name).isEmpty() || out.size() >= 13)
            continue;
        bool twice = false;
        for (const QJsonValue &o : std::as_const(out))
            twice = twice || slug(o.toObject().value("name").toString()) == slug(name);
        if (twice)
            continue;
        out.append(QJsonObject{{"name", name}, {"level", level}, {"subclass", e.value("subclass").toObject()}});
        sum += level;
    }
    if (out.size() < 2) {
        return QJsonArray{QJsonObject{{"name", c.value("className").toString()},
                                      {"level", total},
                                      {"subclass", c.value("subclass").toObject()}}};
    }
    // The first class is the character's own, with its subclass.
    QJsonObject first = out[0].toObject();
    first["name"] = c.value("className").toString().isEmpty() ? first.value("name") : c.value("className");
    if (c.value("subclass").isObject())
        first["subclass"] = c.value("subclass");
    // The total wins: the first class gains or gives up the difference, and
    // the last ones give up any it can't.
    int diff = total - sum;
    first["level"] = std::max(1, first.value("level").toInt() + diff);
    diff -= first.value("level").toInt() - out[0].toObject().value("level").toInt();
    out[0] = first;
    for (int i = int(out.size()) - 1; i > 0 && diff < 0; --i) {
        QJsonObject e = out[i].toObject();
        const int give = std::min(e.value("level").toInt() - 1, -diff);
        e["level"] = e.value("level").toInt() - give;
        diff += give;
        out[i] = e;
    }
    return out;
}

bool multiclassed(const QJsonObject &c) { return classesOf(c).size() > 1; }

QJsonObject asClass(const QJsonObject &c, const QJsonObject &entry) {
    QJsonObject one = c;
    one["className"] = entry.value("name");
    one["sheetLevel"] = entry.value("level");
    one["level"] = entry.value("level");
    if (entry.value("subclass").toObject().isEmpty())
        one.remove("subclass");
    else
        one["subclass"] = entry.value("subclass");
    QJsonObject build = one.value("build").toObject();
    build.remove("classes");
    one["build"] = build;
    return one;
}

QString classText(const QJsonObject &c) {
    const QJsonArray list = classesOf(c);
    if (list.size() < 2)
        return c.value("className").toString();
    QStringList parts;
    for (const QJsonValue &v : list)
        parts << QStringLiteral("%1 %2").arg(v.toObject().value("name").toString()).arg(v.toObject().value("level").toInt());
    return parts.join(" / ");
}

QJsonArray classProficiencies(const QJsonObject &c, const QString &kind) {
    const QJsonArray list = classesOf(c);
    QJsonArray out;
    for (int i = 0; i < list.size(); ++i) {
        const QJsonObject cls = classData(list[i].toObject().value("name").toString());
        QJsonArray granted;
        if (i > 0)
            granted = cls.value("multiclass").toObject().value(kind).toArray();
        else if (kind == "weapons" && rulesOf(c) == "2024" && cls.contains("weapons2024"))
            granted = cls.value("weapons2024").toArray();
        else
            granted = cls.value(kind).toArray();
        for (const QJsonValue &v : granted)
            if (!out.contains(v))
                out.append(v);
    }
    return out;
}

QStringList missingForClass(const QString &className, const QHash<QString, int> &scores) {
    const QJsonObject req = classData(className).value("multiclass").toObject().value("requires").toObject();
    QStringList missing;
    for (const QJsonValue &v : req.value("all").toArray())
        if (scores.value(v.toString()) < 13)
            missing << v.toString();
    const QJsonArray any = req.value("any").toArray();
    bool one = any.isEmpty();
    for (const QJsonValue &v : any)
        one = one || scores.value(v.toString()) >= 13;
    if (!one)
        for (const QJsonValue &v : any)
            missing << v.toString();
    return missing;
}

} // namespace Character
