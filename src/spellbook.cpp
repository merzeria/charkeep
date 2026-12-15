// The spellbook: the spells on a character's sheet (or chosen in the
// builder), the ones added in the app, which are prepared, what each does,
// and casting them with a slot. The app keeps its part in extras.spellbook,
// which the bar plugin passes through untouched:
//   extras.spellbook.prepared  ["Bless", "Cure Wounds"], once the player
//                              has chosen; until then the sheet's say
//   extras.spellbook.own       [{"name": "Shield", "level": 1, "school": ...}]
// Slots used are kept with the resources: see spells.cpp.

#include "backend.h"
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
    const QString list = spellListOf(c);
    if (!list.isEmpty() && m_classSpellsFor != list + rulesName && !m_loading.contains("class-spells")) {
        m_classSpellsFor = list + rulesName;
        m_classSpells.clear();
        emit spellbookChanged();
        // A class without a list (a fighter) simply has none to add from.
        run("class-spells", {"spells", list, "--rules", rulesName}, [this, list, rulesName](const QJsonObject &reply) {
            m_classSpells = reply.value("spells").toArray().toVariantList();
            emit spellbookChanged();
            // Another character's list was asked for meanwhile.
            QTimer::singleShot(0, this, &Backend::loadSpellbook);
        }, true, true);
    }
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

QString Backend::castSpell(int spellLevel, int slotLevel) {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling)
        return QStringLiteral("no-slot");
    if (slotLevel == 0)
        return {};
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
