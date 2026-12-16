// Fighting styles: which ones a class chooses from in its rules, how many
// it has at its level, and which the character has, chosen in the app
// (build.styles) or named on their sheet (build.sheetStyles, kept up to
// date whenever the sheet's features are read).

#include "character.h"

#include <QJsonArray>
#include <QRegularExpression>

namespace Character {

namespace {

// The rules' entry for a style, by its name in any case.
QJsonObject styleData(const QString &name) {
    for (const QJsonValue &v : rules().value("styles").toArray())
        if (v.toObject().value("name").toString().compare(name.trimmed(), Qt::CaseInsensitive) == 0)
            return v.toObject();
    return {};
}

} // namespace

QString knownStyle(const QString &name) { return styleData(name).value("name").toString(); }

namespace {
QJsonArray styleOptionsOne(const QJsonObject &c);
int styleCountOne(const QJsonObject &c);
}

// With several classes, every class's choices, and one from each that has
// them (two different styles, then).
QJsonArray styleOptions(const QJsonObject &c) {
    QJsonArray out;
    for (const QJsonValue &v : classesOf(c))
        for (const QJsonValue &name : styleOptionsOne(asClass(c, v.toObject())))
            if (!out.contains(name))
                out.append(name);
    return out;
}

int styleCount(const QJsonObject &c) {
    int n = 0;
    for (const QJsonValue &v : classesOf(c))
        n += styleCountOne(asClass(c, v.toObject()));
    return n;
}

namespace {

QJsonArray styleOptionsOne(const QJsonObject &c) {
    const QString rulesName = rulesOf(c);
    const QString cls = slug(c.value("className").toString());
    QJsonArray out;
    for (const QJsonValue &v : rules().value("styles").toArray()) {
        const QJsonObject s = v.toObject();
        for (const QJsonValue &name : s.value("classes").toObject().value(rulesName).toArray())
            if (slug(name.toString()) == cls) {
                out.append(s.value("name"));
                break;
            }
    }
    return out;
}

int styleCountOne(const QJsonObject &c) {
    const QString cls = slug(c.value("className").toString());
    const int level = levelOf(c);
    const bool is2024 = rulesOf(c) == "2024";
    const QString sub = c.value("subclass").toObject().value("name").toString().toLower();
    int n = 0;
    if (cls == "fighter") {
        n = 1;
        // The Champion's Additional Fighting Style.
        if (sub.contains("champion") && level >= (is2024 ? 7 : 10))
            n = 2;
    } else if ((cls == "paladin" || cls == "ranger") && level >= 2) {
        n = 1;
    }
    return n;
}

} // namespace

QStringList stylesOf(const QJsonObject &c) {
    QStringList out;
    const QJsonObject build = c.value("build").toObject();
    for (const char *key : {"sheetStyles", "styles"})
        for (const QJsonValue &v : build.value(key).toArray()) {
            const QString name = knownStyle(v.toString());
            if (!name.isEmpty() && !out.contains(name))
                out << name;
        }
    return out;
}

QString styleText(const QString &name, const QString &rulesName) {
    const QJsonObject s = styleData(name);
    if (rulesName == "2024" && s.contains("text2024"))
        return s.value("text2024").toString();
    return s.value("text").toString();
}

QStringList stylesOnSheet(const QJsonArray &sections) {
    // D&D Beyond's 2024 sheets list the style as a feat by its own name;
    // others write "Fighting Style: Archery" or "Fighting Style (Archery)".
    static const QRegularExpression named(QStringLiteral("^fighting style\\s*[:(\\-–]\\s*([^)]+)\\)?$"),
                                          QRegularExpression::CaseInsensitiveOption);
    QStringList out;
    for (const QJsonValue &section : sections)
        for (const QJsonValue &f : section.toObject().value("features").toArray()) {
            const QString title = f.toObject().value("name").toString().trimmed();
            QString name = knownStyle(title);
            if (name.isEmpty()) {
                const auto m = named.match(title);
                if (m.hasMatch())
                    name = knownStyle(m.captured(1));
            }
            if (!name.isEmpty() && !out.contains(name))
                out << name;
        }
    return out;
}

// D&D Beyond writes the subclass as the choice made in the feature it's
// picked with:
//   * Cleric Subclass • PHB-2024 71
//      | Light Domain
// A subclass from outside the books (Critical Role's Gunslinger) leaves that
// choice empty and has a section of its own straight after the class's
// features, "Gunslinger (CR)".
QHash<QString, QString> subclassesOnSheet(const QJsonArray &sections) {
    static const QRegularExpression pick(
        QStringLiteral("(subclass|archetype)$|^(divine domain|primal path|bard college|druid circle|sacred oath|"
                       "ranger conclave|sorcerous origin|otherworldly patron|arcane tradition|monastic tradition|"
                       "artificer specialist|blood hunter order|mystic order)$"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression classSection(QStringLiteral("^(.+?) features$"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression notSubclass(QStringLiteral("traits$|^feats$|background|features$"),
                                                QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression source(QStringLiteral("\\s*\\([^)]{0,20}\\)\\s*$"));
    QHash<QString, QString> out;
    QString waiting;  // a class whose pick named nothing: the next section may
    for (const QJsonValue &v : sections) {
        const QJsonObject section = v.toObject();
        const QString title = section.value("title").toString().simplified();
        const auto m = classSection.match(title);
        if (m.hasMatch() && !classData(m.captured(1)).isEmpty()) {
            const QString cls = slug(m.captured(1));
            waiting.clear();
            for (const QJsonValue &f : section.value("features").toArray()) {
                if (!pick.match(f.toObject().value("name").toString().simplified()).hasMatch())
                    continue;
                const QString chosen = f.toObject().value("uses").toArray().at(0).toString().simplified();
                if (!chosen.isEmpty() && chosen.size() <= 60)
                    out.insert(cls, chosen);
                else
                    waiting = cls;
            }
            continue;
        }
        if (!waiting.isEmpty() && !out.contains(waiting) && !notSubclass.match(title).hasMatch()) {
            const QString name = QString(title).remove(source).trimmed();
            if (!name.isEmpty() && name.size() <= 60)
                out.insert(waiting, name);
        }
        waiting.clear();
    }
    return out;
}

} // namespace Character
