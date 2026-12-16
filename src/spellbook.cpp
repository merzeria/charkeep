// The spellbook: the spells on a character's sheet (or chosen in the
// builder), the ones added in the app, which are prepared, what each does,
// and casting them with a slot. The app keeps its part in extras.spellbook,
// which the bar plugin passes through untouched:
//   extras.spellbook.prepared  ["Bless", "Cure Wounds"], once the player
//                              has chosen; until then the sheet's say
//   extras.spellbook.own       [{"name": "Shield", "level": 1, "school": ...}]
// Slots used are kept with the resources: see spells.cpp.

#include "backend.h"
#include "sessionlog.h"
#include "character.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>
#include <QTimer>
#include <algorithm>

namespace {

constexpr int kMaxOwnSpells = 60;
constexpr int kMaxPrepared = 150;

QString cleaned(const QString &text, int limit) {
    QString out = text;
    out.replace(QRegularExpression("[\\x00-\\x1f\\x7f]+"), " ");
    return out.simplified().left(limit);
}

QJsonObject spellbookOf(const QJsonObject &o) {
    return o.value("extras").toObject().value("spellbook").toObject();
}

void setSpellbook(QJsonObject &o, const QJsonObject &book) {
    QJsonObject extras = o.value("extras").toObject();
    extras["spellbook"] = book;
    o["extras"] = extras;
}

QJsonObject tableOf(const QJsonObject &o) {
    return o.value("extras").toObject().value("table").toObject();
}

void setTable(QJsonObject &o, const QJsonObject &table) {
    QJsonObject extras = o.value("extras").toObject();
    extras["table"] = table;
    o["extras"] = extras;
}

// The class whose list a character casts from: a fighter or rogue who casts
// does so from the wizard's.
QString spellListOf(const QVariantMap &c) {
    const QString cls = c.value("className").toString().trimmed().toLower();
    const QString sub = c.value("subclass").toMap().value("name").toString();
    if (sub.compare("Eldritch Knight", Qt::CaseInsensitive) == 0 || sub.compare("Arcane Trickster", Qt::CaseInsensitive) == 0)
        return QStringLiteral("wizard");
    return cls;
}

} // namespace

void Backend::loadSpellbook() {
    const QVariantMap c = character();
    if (c.isEmpty())
        return;
    const QString rulesName = c.value("rules").toString() == "2024" ? QStringLiteral("2024") : QStringLiteral("2014");
    // Every class's list, for a character with several: each spell says
    // which of the character's classes have it ("classes").
    QStringList lists, owners;
    const QJsonObject asJson = QJsonObject::fromVariantMap(c);
    for (const QJsonValue &v : Character::classesOf(asJson)) {
        const QString list = spellListOf(Character::asClass(asJson, v.toObject()).toVariantMap());
        if (list.isEmpty() || lists.contains(list))
            continue;
        lists << list;
        owners << v.toObject().value("name").toString();
    }
    const QString key = lists.join(',') + rulesName;
    if (m_classSpellsFor != key) {
        m_classSpellsFor = key;
        m_classSpellsByList.clear();
        m_classSpells.clear();
        emit spellbookChanged();
    }
    // One list at a time; each reply asks for the next. A class without a
    // list (a fighter) simply has none to add from.
    for (int i = 0; i < lists.size() && !m_loading.contains("class-spells"); ++i) {
        const QString list = lists[i];
        if (m_classSpellsByList.contains(list))
            continue;
        run("class-spells", {"spells", list, "--rules", rulesName}, [this, list, key](const QJsonObject &reply) {
            if (m_classSpellsFor == key) {
                m_classSpellsByList[list] = reply.value("spells").toArray().toVariantList();
                mergeClassSpells();
            }
            // The next list, or another character's asked for meanwhile.
            QTimer::singleShot(0, this, &Backend::loadSpellbook);
        }, true, true);
        break;
    }
    m_classSpellOwners.clear();
    for (int i = 0; i < lists.size(); ++i)
        m_classSpellOwners << qMakePair(lists[i], owners[i]);
    const QString pdf = c.value("pdf").toString();
    const QDateTime time = QFileInfo(pdf).lastModified();
    if (pdf.isEmpty() || !QFileInfo::exists(pdf) || (pdf == m_spellbookPdf && time == m_spellbookTime)
        || m_loading.contains("spellbook"))
        return;
    run(
        "spellbook", {"spellbook", pdf},
        [this, pdf, time](const QJsonObject &reply) {
            m_spellbook = reply.toVariantMap();
            m_spellbookPdf = pdf;
            m_spellbookTime = time;
            emit spellbookChanged();
            if (character().value("pdf").toString() != pdf)
                loadSpellbook();
        },
        true);
}

void Backend::loadSpell(const QString &rawName) {
    const QString name = cleaned(rawName, 80);
    const QString key = name.toLower();
    if (name.isEmpty() || m_spellTexts.contains(key) || m_spellLookups.contains(key) || m_spellLookups.size() > 4)
        return;
    const QString rulesName = character().value("rules").toString() == "2024" ? QStringLiteral("2024") : QStringLiteral("2014");
    const QString job = "spell:" + key;
    m_spellLookups << key;
    // A lookup that fails says nothing to the window (the page says the wiki
    // has no such spell); it's remembered as missing, so it isn't asked again.
    auto *watch = new QObject(this);
    connect(
        this, &Backend::loadingChanged, watch,
        [this, watch, job, key] {
            if (m_loading.contains(job))
                return;
            watch->deleteLater();
            m_spellLookups.removeAll(key);
            if (!m_spellTexts.contains(key)) {
                m_spellTexts[key] = QVariantMap{{"missing", true}};
                emit spellTextsChanged();
            }
        },
        Qt::QueuedConnection);
    run(job, {"spell", name, "--rules", rulesName}, [this, key](const QJsonObject &reply) {
        m_spellTexts[key] = reply.value("spell").toObject().toVariantMap();
        emit spellTextsChanged();
    }, true, true);
}

QString Backend::castSpell(int spellLevel, int slotLevel, const QString &name) {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling)
        return QStringLiteral("no-slot");
    const QString spell = cleaned(name, 80);
    auto logCast = [&] {
        if (!spell.isEmpty())
            m_log->add({{"kind", "cast"}, {"id", c.value("id")}, {"name", c.value("name")}, {"spell", spell}, {"slot", slotLevel}});
    };
    if (slotLevel == 0) {
        logCast();
        return {};
    }
    if (slotLevel > 0 && slotLevel < spellLevel)
        return QStringLiteral("no-slot");
    bool cast = false;
    const bool saved = saveCharacter(c.value("id").toString(), [&](QJsonObject &o) {
        const QJsonObject have = Character::spellSlots(o);
        QJsonObject table = tableOf(o);
        if (slotLevel < 0) {
            const QJsonObject pact = have.value("pact").toObject();
            if (pact.value("left").toInt() <= 0 || pact.value("level").toInt() < spellLevel)
                return;
            table["pactUsed"] = pact.value("used").toInt() + 1;
        } else {
            for (const QJsonValue &v : have.value("slots").toArray()) {
                const QJsonObject s = v.toObject();
                if (s.value("level").toInt() != slotLevel || s.value("left").toInt() <= 0)
                    continue;
                QJsonObject used = table.value("slotsUsed").toObject();
                used[QString::number(slotLevel)] = s.value("used").toInt() + 1;
                table["slotsUsed"] = used;
            }
            if (table == tableOf(o))
                return;
        }
        setTable(o, table);
        cast = true;
    });
    if (!saved || !cast)
        return QStringLiteral("no-slot");
    load();
    logCast();
    return {};
}

void Backend::useSlot(int level, int count) {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling || count == 0)
        return;
    if (saveCharacter(c.value("id").toString(), [&](QJsonObject &o) {
            const QJsonObject have = Character::spellSlots(o);
            QJsonObject table = tableOf(o);
            if (level < 0) {
                const QJsonObject pact = have.value("pact").toObject();
                const int now = std::clamp(pact.value("used").toInt() + count, 0, pact.value("max").toInt());
                if (now > 0)
                    table["pactUsed"] = now;
                else
                    table.remove("pactUsed");
            } else {
                QJsonObject used = table.value("slotsUsed").toObject();
                for (const QJsonValue &v : have.value("slots").toArray()) {
                    const QJsonObject s = v.toObject();
                    if (s.value("level").toInt() != level)
                        continue;
                    const int now = std::clamp(s.value("used").toInt() + count, 0, s.value("max").toInt());
                    if (now > 0)
                        used[QString::number(level)] = now;
                    else
                        used.remove(QString::number(level));
                }
                if (used.isEmpty())
                    table.remove("slotsUsed");
                else
                    table["slotsUsed"] = used;
            }
            setTable(o, table);
        }))
        load();
}

void Backend::setPrepared(const QStringList &names) {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling)
        return;
    QJsonArray list;
    QStringList seen;
    for (const QString &raw : names) {
        const QString name = cleaned(raw, 80);
        if (name.isEmpty() || seen.contains(name.toLower()) || list.size() >= kMaxPrepared)
            continue;
        seen << name.toLower();
        list.append(name);
    }
    if (saveCharacter(c.value("id").toString(), [&](QJsonObject &o) {
            QJsonObject book = spellbookOf(o);
            book["prepared"] = list;
            setSpellbook(o, book);
        }))
        load();
}

QString Backend::addSpell(const QVariantMap &spell) {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling)
        return QStringLiteral("name");
    const QString name = cleaned(spell.value("name").toString(), 80);
    if (name.isEmpty())
        return QStringLiteral("name");
    QString problem;
    const bool saved = saveCharacter(c.value("id").toString(), [&](QJsonObject &o) {
        QJsonObject book = spellbookOf(o);
        QJsonArray own = book.value("own").toArray();
        for (const QJsonValue &v : own)
            if (v.toObject().value("name").toString().compare(name, Qt::CaseInsensitive) == 0)
                problem = QStringLiteral("exists");
        if (problem.isEmpty() && own.size() >= kMaxOwnSpells)
            problem = QStringLiteral("full");
        if (!problem.isEmpty())
            return;
        QJsonObject entry{{"name", name}, {"level", std::clamp(spell.value("level").toInt(), 0, 9)}};
        // The class it's cast through, for a character with several.
        if (!spell.value("classes").toStringList().isEmpty())
            entry["class"] = cleaned(spell.value("classes").toStringList().first(), 40);
        for (const char *key : {"school", "time", "range", "duration", "components"}) {
            const QString value = cleaned(spell.value(key).toString(), 60);
            if (!value.isEmpty())
                entry[key] = value;
        }
        own.append(entry);
        book["own"] = own;
        setSpellbook(o, book);
    });
    if (!problem.isEmpty())
        return problem;
    if (!saved)
        return QStringLiteral("store");
    load();
    return {};
}

void Backend::removeSpell(int index) {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling)
        return;
    if (saveCharacter(c.value("id").toString(), [&](QJsonObject &o) {
            QJsonObject book = spellbookOf(o);
            QJsonArray own = book.value("own").toArray();
            if (index < 0 || index >= own.size())
                return;
            const QString name = own.at(index).toObject().value("name").toString();
            own.removeAt(index);
            book["own"] = own;
            // Gone from the book, gone from the day's preparations.
            QJsonArray prepared;
            for (const QJsonValue &v : book.value("prepared").toArray())
                if (v.toString().compare(name, Qt::CaseInsensitive) != 0)
                    prepared.append(v);
            if (book.contains("prepared"))
                book["prepared"] = prepared;
            setSpellbook(o, book);
        }))
        load();
}

// The lists fetched so far as one, each spell once, with the character's
// classes that have it.
void Backend::mergeClassSpells() {
    QVariantList merged;
    QHash<QString, int> at;
    for (const auto &[list, owner] : std::as_const(m_classSpellOwners)) {
        for (const QVariant &v : m_classSpellsByList.value(list)) {
            QVariantMap spell = v.toMap();
            const QString name = spell.value("name").toString().toLower();
            if (at.contains(name)) {
                QVariantMap was = merged[at[name]].toMap();
                was["classes"] = was.value("classes").toStringList() << owner;
                merged[at[name]] = was;
                continue;
            }
            spell["classes"] = QStringList{owner};
            at[name] = int(merged.size());
            merged << spell;
        }
    }
    m_classSpells = merged;
    emit spellbookChanged();
}
