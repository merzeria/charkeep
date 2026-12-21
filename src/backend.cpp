#include "syncserver.h"
#include "backend.h"
#include "datafolder.h"
#include "encounter.h"
#include "sessionlog.h"
#include "settings.h"
#include "updates.h"
#include "character.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QEventLoopLocker>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <memory>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

const int kXpForLevel[20] = {0,     300,    900,    2700,   6500,   14000,  23000,  34000,  48000,  64000,
                             85000, 100000, 120000, 140000, 165000, 195000, 225000, 265000, 305000, 355000};
const QStringList kAbilities{"str", "dex", "con", "int", "wis", "cha"};
const int kMaxCharacters = 50;

// sheet.py is compiled into the binary and runs from the cache, rewritten
// only when this build's copy differs from the one there.
QStringList bundledHelper() {
    QFile source(":/sheet.py");
    if (!source.open(QIODevice::ReadOnly))
        return {};
    const QByteArray code = source.readAll();
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    const QString path = directory + "/sheet.py";
    QFile existing(path);
    if (!existing.open(QIODevice::ReadOnly) || existing.readAll() != code) {
        existing.close();
        QDir().mkpath(directory);
        QSaveFile out(path);
        out.setDirectWriteFallback(false);
        if (!out.open(QIODevice::WriteOnly) || out.write(code) != code.size() || !out.commit())
            return {};
    }
    // -X utf8: files and output in UTF-8 on Windows too, where the default
    // is the system's code page.
#ifdef Q_OS_WIN
    // The portable build carries its own Python, with pypdf, beside the app.
    const QString bundled = QCoreApplication::applicationDirPath() + "/python/python.exe";
    const QString python = QFileInfo::exists(bundled) ? bundled : QStringLiteral("python");
#else
    const QString python = QStringLiteral("python3");
#endif
    return {python, "-I", "-X", "utf8", path};
}

int levelOf(const QVariantMap &c) {
    return c.value("milestone").toBool() ? qBound(1, c.value("level").toInt(), 20)
                                         : Backend::levelForXp(c.value("xp").toInt());
}

int sheetLevelOf(const QVariantMap &c) {
    return c.contains("sheetLevel") ? qBound(1, c.value("sheetLevel").toInt(), 20) : levelOf(c);
}

// Eldritch Knights and Arcane Tricksters cast from the wizard's list with a
// third of a caster's slots, which their class table doesn't show.
bool thirdCaster(const QString &subclass) {
    return subclass.compare("Eldritch Knight", Qt::CaseInsensitive) == 0
           || subclass.compare("Arcane Trickster", Qt::CaseInsensitive) == 0;
}

QString signedNumber(int n) {
    return n >= 0 ? QStringLiteral("+%1").arg(n) : QString::number(n);
}

} // namespace

Backend::Backend(const QString &storePath, const QStringList &helper, QObject *parent)
    : QObject(parent), m_storePath(storePath.isEmpty() ? defaultStorePath() : storePath),
      m_helper(helper.isEmpty() ? bundledHelper() : helper) {
    // Tests and screenshots point the app at a list of their own.
    m_storeFixed = !qEnvironmentVariableIsEmpty("CHARKEEP_STORE");
    // The sample party's folder: beside a list given by tests, so they never
    // write in the user's own.
    m_sampleFolder = storePath.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/sample"
                                         : QFileInfo(m_storePath).absolutePath() + "/sample-party";
    DataFolder::clearSample(m_sampleFolder, QFileInfo(m_storePath).absolutePath());
    m_settingsPath = storePath.isEmpty() && qEnvironmentVariableIsEmpty("CHARKEEP_STORE")
                         ? QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/charkeep.ini"
                         : QFileInfo(m_storePath).absolutePath() + "/.charkeep-window.ini";
    m_listOpen = QSettings(m_settingsPath, QSettings::IniFormat).value("window/listOpen", true).toBool();
    m_settings = new Settings(m_settingsPath, this);
    m_updates = new Updates(m_settingsPath, QCoreApplication::applicationVersion(), Updates::kSource, this);
    m_phoneSync = new SyncServer(m_storePath, this);
    connect(m_phoneSync, &SyncServer::storeReplaced, this, [this] { load(); });
    // The bar plugin writes the store too; follow it, once its write settles.
    m_reload.setSingleShot(true);
    m_reload.setInterval(150);
    connect(&m_reload, &QTimer::timeout, this, &Backend::load);
    m_encounter = new Encounter(this, QFileInfo(m_storePath).absolutePath() + "/encounter.json", this);
    m_log = new SessionLog(QFileInfo(m_storePath).absolutePath() + "/session-log.json", this);
    // The picture prompt follows the character and what they carry.
    connect(this, &Backend::currentChanged, this, &Backend::picturePromptsChanged);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_reload, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_reload, qOverload<>(&QTimer::start));
    // Hit points change several times in a fight; the sheet gets them once
    // they settle.
    m_sheetWrite.setSingleShot(true);
    m_sheetWrite.setInterval(2500);
    connect(&m_sheetWrite, &QTimer::timeout, this, &Backend::flushSheetWrites);
    load();
}

QString Backend::defaultStorePath() {
    // CHARKEEP_STORE points the app at another list, to try it on made-up
    // characters without touching the real ones.
    const QString other = qEnvironmentVariable("CHARKEEP_STORE");
    if (!other.isEmpty())
        return other;
    const QString ini = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/charkeep.ini";
    // Trying the app on the sample party.
    if (QSettings(ini, QSettings::IniFormat).value("data/sample").toBool())
        return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/sample/characters.json";
    // A folder chosen in Settings, such as one OneDrive or Dropbox keeps.
    const QString chosen = DataFolder::chosen(ini);
    if (!chosen.isEmpty())
        return chosen + "/characters.json";
    // In the Documents folder, beside the sheets the app makes, where it is
    // easy to find, back up, or copy to another computer as one folder.
    const QString path = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/Character Keeper/characters.json";
    moveOldStore(QDir::homePath() + "/.local/share/charkeep/characters.json", path);
    return path;
}

void Backend::moveOldStore(const QString &from, const QString &to) {
    // The list used to be hidden in ~/.local/share. It is copied over once,
    // and the old file renamed so nothing goes on reading a stale copy.
    if (QFileInfo::exists(to) || !QFileInfo::exists(from))
        return;
    QDir().mkpath(QFileInfo(to).absolutePath());
    if (QFile::copy(from, to))
        QFile::rename(from, from + ".old");
}

QString Backend::absolutePdf(const QString &pdf) const {
    // A sheet in the list's own folder is kept by its path from there, so
    // the folder can move between computers and still find it.
    if (pdf.isEmpty() || pdf.startsWith('/'))
        return pdf;
    if (pdf.split('/').contains(".."))
        return {};
    return QFileInfo(m_storePath).absolutePath() + "/" + pdf;
}

QString Backend::portablePdf(const QString &pdf) const {
    const QString folder = QFileInfo(m_storePath).absolutePath() + "/";
    return pdf.startsWith(folder) ? pdf.mid(folder.size()) : pdf;
}

int Backend::levelForXp(int xp) {
    int level = 1;
    for (int i = 1; i < 20; ++i)
        if (xp >= kXpForLevel[i])
            level = i + 1;
    return level;
}

int Backend::xpForLevel(int level) {
    return kXpForLevel[qBound(1, level, 20) - 1];
}

// ---------------------------------------------------------------- the store

void Backend::watch() {
    // A write replaces the file, which drops it from the watcher, so it is
    // added again each time; the nearest folder that exists catches the store
    // appearing for the first time.
    if (!m_watcher.files().isEmpty())
        m_watcher.removePaths(m_watcher.files());
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());
    if (QFileInfo::exists(m_storePath))
        m_watcher.addPath(m_storePath);
    QString folder = QFileInfo(m_storePath).absolutePath();
    while (!QFileInfo::exists(folder) && folder != "/")
        folder = QFileInfo(folder).absolutePath();
    m_watcher.addPath(folder);
}

// The app's numbers for the bar plugin, in extras.app: it rolls with them
// rather than the sheet's while they're for the character's level.
static void withNumbers(QJsonObject &c) {
    QJsonObject extras = c.value("extras").toObject();
    extras["app"] = Character::forPlugin(Character::derive(c));
    c["extras"] = extras;
}

static bool numbersCurrent(QJsonObject c) {
    const QJsonValue before = c.value("extras").toObject().value("app");
    withNumbers(c);
    // Compared as text, after the round trip a save makes, so 3 and 3.0
    // are the same.
    const auto text = [](const QJsonValue &v) {
        return QJsonDocument::fromJson(QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact))
            .toJson(QJsonDocument::Compact);
    };
    return text(before) == text(c.value("extras").toObject().value("app"));
}

void Backend::load() {
    watch();
    const QString keep = character().value("id").toString();
    static const QRegularExpression validId("^[a-z0-9-]{1,40}$");
    QVariantList list;
    QStringList stale;
    QFile file(m_storePath);
    m_storeMissing = !file.exists();
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonArray array = QJsonDocument::fromJson(file.readAll()).object().value("characters").toArray();
        for (const QJsonValue &value : array) {
            QVariantMap c = value.toObject().toVariantMap();
            c["pdf"] = absolutePdf(c.value("pdf").toString());
            if (!validId.match(c.value("id").toString()).hasMatch() || c.value("name").toString().trimmed().isEmpty())
                continue;
            // Checked on the character as it's stored, as saveCharacter sees it.
            if (!numbersCurrent(value.toObject()))
                stale << c.value("id").toString();
            c["levelNow"] = levelOf(c);
            c["sheetLevel"] = sheetLevelOf(c);
            c["due"] = levelOf(c) > sheetLevelOf(c);
            c["pictures"] = picturesOf(c);
            list << c;
            if (list.size() >= kMaxCharacters)
                break;
        }
    }
    m_characters = list;
    m_current = list.isEmpty() ? -1 : 0;
    // A store that couldn't be read says nothing about what changed.
    if (!m_storeMissing && !list.isEmpty())
        m_log->observe(list);
    // A character changed elsewhere (levelled up in the plugin, or saved by
    // an older Character Keeper) gets the app's numbers again. Saving reloads, and
    // then they match, so this settles after one write.
    if (!stale.isEmpty())
        QTimer::singleShot(0, this, [this, stale] {
            for (const QString &id : stale)
                saveCharacter(id, [](QJsonObject &) {});
        });
    for (int i = 0; i < list.size(); ++i)
        if (list[i].toMap().value("id").toString() == keep)
            m_current = i;
    emit charactersChanged();
    emit currentChanged();
    if (m_leveling && character().value("id").toString() != m_levelingId)
        cancelLevelUp();
}

bool Backend::saveCharacter(const QString &id, const std::function<void(QJsonObject &)> &change) {
    // Read again right before writing, so what the plugin wrote meanwhile
    // stays, as do the fields this app doesn't know.
    QFile file(m_storePath);
    if (!file.open(QIODevice::ReadOnly)) {
        fail("store");
        return false;
    }
    QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    QJsonArray list = root.value("characters").toArray();
    bool found = false;
    for (int i = 0; i < list.size() && !found; ++i) {
        QJsonObject c = list[i].toObject();
        if (c.value("id").toString() == id) {
            c["pdf"] = absolutePdf(c.value("pdf").toString());
            change(c);
            withNumbers(c);
            c["pdf"] = portablePdf(c.value("pdf").toString());
            list[i] = c;
            found = true;
        }
    }
    if (!found) {
        fail("store");
        return false;
    }
    root["characters"] = list;
    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);
    QSaveFile out(m_storePath);
    out.setDirectWriteFallback(false);
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
        fail("store");
        return false;
    }
    return true;
}

void Backend::setCurrent(int index) {
    if (index < 0 || index >= m_characters.size() || index == m_current || m_leveling)
        return;
    m_current = index;
    dismissResult();
    emit currentChanged();
}

void Backend::selectId(const QString &id) {
    for (int i = 0; i < m_characters.size(); ++i)
        if (m_characters[i].toMap().value("id").toString() == id)
            setCurrent(i);
}

QVariantMap Backend::character() const {
    return m_characters.value(m_current).toMap();
}

QObject *Backend::encounterObject() const {
    return m_encounter;
}

QObject *Backend::updatesObject() const { return m_updates; }
QObject *Backend::phoneSyncObject() const { return m_phoneSync; }

QObject *Backend::sessionLogObject() const {
    return m_log;
}

QObject *Backend::settingsObject() const {
    return m_settings;
}

QVariantMap Backend::characterWithId(const QString &id) const {
    if (id.isEmpty())
        return character();
    for (const QVariant &v : m_characters)
        if (v.toMap().value("id").toString() == id)
            return v.toMap();
    return {};
}

int Backend::targetLevel() const {
    const QVariantMap c = character();
    if (c.isEmpty())
        return 0;
    const int sheet = sheetLevelOf(c);
    if (sheet >= 20)
        return 0;
    // One level at a time, so each level's choices are its own. A milestone
    // character levels when the table says so.
    if (levelOf(c) > sheet || c.value("milestone").toBool())
        return sheet + 1;
    return 0;
}

int Backend::xpNeeded() const {
    const QVariantMap c = character();
    if (c.isEmpty() || c.value("milestone").toBool() || sheetLevelOf(c) >= 20)
        return 0;
    return qMax(0, xpForLevel(sheetLevelOf(c) + 1) - c.value("xp").toInt());
}

QString Backend::rules() const {
    return character().value("rules").toString() == "2024" ? "2024" : "2014";
}

// ---------------------------------------------------------------- the helper

void Backend::run(const QString &job, const QStringList &args, std::function<void(const QJsonObject &)> done,
                  bool always, bool quiet) {
    if (m_helper.isEmpty()) {
        fail("python");
        return;
    }
    auto *process = new QProcess(this);
    // Closing the window mid-write still lets the write finish.
    auto locker = std::make_shared<QEventLoopLocker>();
    const int session = m_session;
    setLoading(job, true);
    connect(process, &QProcess::finished, this,
            [this, process, job, session, always, quiet, done, locker](int, QProcess::ExitStatus status) {
                process->deleteLater();
                const QJsonObject reply = QJsonDocument::fromJson(process->readAllStandardOutput().trimmed()).object();
                const bool ok = status == QProcess::NormalExit && reply.value("ok").toBool();
                // The error is recorded before the job stops loading, so a
                // caller watching the loading list sees why.
                if (!ok && !quiet && (always || session == m_session))
                    fail(reply.isEmpty() || status != QProcess::NormalExit ? QStringLiteral("helper") : reply.value("error").toString());
                if (!ok && quiet)
                    m_quietError = reply.value("error").toString();
                setLoading(job, false);
                if (ok && (always || session == m_session))
                    done(reply);
            });
    connect(process, &QProcess::errorOccurred, this, [this, process, job](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        process->deleteLater();
        setLoading(job, false);
        fail("python");
    });
#ifdef Q_OS_WIN
    // A console program started from a window app opens a console window of
    // its own, flashing up for every read and write.
    process->setCreateProcessArgumentsModifier(
        [](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
#endif
    process->start(m_helper.first(), m_helper.mid(1) + args);
}

void Backend::setLoading(const QString &job, bool on) {
    if (on)
        m_loading << job;
    else
        m_loading.removeOne(job);
    emit loadingChanged();
    emit wizardChanged();
}

void Backend::fail(const QString &code) {
    m_error = code.isEmpty() ? QStringLiteral("helper") : code;
    emit errorChanged();
}

void Backend::clearError() {
    if (m_error.isEmpty())
        return;
    m_error.clear();
    emit errorChanged();
}

// ---------------------------------------------------------------- the level-up

void Backend::startLevelUp() {
    const QVariantMap c = character();
    const int to = targetLevel();
    if (c.isEmpty() || to == 0 || m_leveling)
        return;
    ++m_session;
    m_leveling = true;
    m_levelingId = c.value("id").toString();
    m_from = sheetLevelOf(c);
    m_to = to;
    m_plan.clear();
    m_steps.clear();
    m_step = 0;
    m_choices = {{"asiMode", "scores"}};
    m_result.clear();
    clearError();
    emit resultChanged();
    // The levels go to the character's first class, unless another is chosen.
    m_levelClass = Character::classesOf(QJsonObject::fromVariantMap(c)).at(0).toObject().value("name").toString();
    requestPlan();
}

// The plan for the class the levels go to, from its own level: features,
// ability increases, subclass and spells follow the class's levels, while
// XP, the proficiency bonus and the sheet follow the total.
void Backend::requestPlan() {
    const QVariantMap c = character();
    m_classFrom = 0;
    for (const QJsonValue &v : Character::classesOf(QJsonObject::fromVariantMap(c)))
        if (Character::slug(v.toObject().value("name").toString()) == Character::slug(m_levelClass))
            m_classFrom = v.toObject().value("level").toInt();
    m_classTo = std::min(20, m_classFrom + (m_to - m_from));
    m_plan.clear();
    m_steps = {QStringLiteral("class")};
    m_subclasses.clear();
    m_feats.clear();
    m_spells.clear();
    m_spellsFor.clear();
    for (const char *key : {"hp", "asi", "feat", "subclass", "spells", "skill"})
        m_choices.remove(key);
    m_choices["asiMode"] = "scores";
    emit listsChanged();
    emit wizardChanged();
    const QString pdf = c.value("pdf").toString();
    const int session = m_session;
    run("plan",
        {"plan", pdf.isEmpty() ? "-" : pdf, "--class", m_levelClass, "--rules", rules(), "--from",
         QString::number(m_classFrom), "--to", QString::number(m_classTo)},
        [this, session](const QJsonObject &reply) {
            if (session == m_session)
                planArrived(reply.value("plan").toObject().toVariantMap());
        });
}

void Backend::chooseLevelClass(const QString &name) {
    const QString known = Character::classData(name).isEmpty() ? QString() : name.trimmed();
    if (!m_leveling || known.isEmpty() || m_loading.contains("plan")
        || Character::slug(known) == Character::slug(m_levelClass))
        return;
    m_levelClass = known;
    ++m_session;
    requestPlan();
}

QVariantList Backend::levelClassOptions() const {
    const QJsonObject c = QJsonObject::fromVariantMap(character());
    if (!m_leveling || c.isEmpty())
        return {};
    // Multiclassing needs 13 in the abilities of the classes the character
    // has and of the new one; a warning, as tables bend it.
    QHash<QString, int> scores;
    const QJsonObject abilities = Character::derive(c).value("abilities").toObject();
    for (const QString &a : kAbilities)
        scores[a] = abilities.value(a).toObject().value("score").toInt(10);
    const QJsonArray have = Character::classesOf(c);
    QStringList ownMissing;
    if (have.size() >= 1)
        for (const QJsonValue &v : have)
            ownMissing += Character::missingForClass(v.toObject().value("name").toString(), scores);
    QVariantList out;
    QStringList seen;
    for (const QJsonValue &v : have) {
        const QString name = v.toObject().value("name").toString();
        seen << Character::slug(name);
        out << QVariantMap{{"name", name}, {"level", v.toObject().value("level").toInt()}, {"own", true},
                           {"chosen", Character::slug(name) == Character::slug(m_levelClass)}, {"missing", QStringList()}};
    }
    QStringList names = Character::rules().value("classes").toObject().keys();
    std::sort(names.begin(), names.end());
    for (const QString &key : names) {
        if (seen.contains(key) || !Character::classInRules(key, Character::rulesOf(c)))
            continue;
        QStringList missing = Character::missingForClass(key, scores);
        for (const QString &m : ownMissing)
            if (!missing.contains(m))
                missing << m;
        const QString name = Character::classTitle(key);
        out << QVariantMap{{"name", name}, {"level", 0}, {"own", false},
                           {"chosen", key == Character::slug(m_levelClass)}, {"missing", missing}};
    }
    return out;
}

// The skills a new class lets the character pick one of: a bard any, a
// ranger or rogue one of the class's own. Other classes, and a class the
// character already has, bring none.
QStringList Backend::levelSkillKeys() const {
    if (!m_leveling || m_classFrom > 0 || m_levelClass.isEmpty())
        return {};
    const QJsonObject data = Character::classData(m_levelClass);
    bool oneSkill = false;
    for (const QJsonValue &v : data.value("multiclass").toObject().value("other").toArray())
        oneSkill = oneSkill || v.toString() == "one skill";
    if (!oneSkill)
        return {};
    QStringList keys;
    for (const QJsonValue &v : data.value("skills").toArray())
        keys << v.toString();
    return keys;
}

// The skills to pick from, with those the character is already proficient in
// marked, since picking one again gains nothing.
QVariantList Backend::levelSkillOptions() const {
    const QJsonObject skills = Character::derive(QJsonObject::fromVariantMap(character())).value("skills").toObject();
    const QString chosen = m_choices.value("skill").toString();
    QVariantList out;
    for (const QString &key : levelSkillKeys())
        out << QVariantMap{{"key", key}, {"has", skills.value(key).toObject().value("prof").toDouble() >= 1},
                           {"chosen", key == chosen}};
    return out;
}

void Backend::chooseLevelSkill(const QString &key) {
    if (!levelSkillKeys().contains(key))
        return;
    for (const QVariant &v : levelSkillOptions())
        if (v.toMap().value("key") == key && v.toMap().value("has").toBool())
            return;
    m_choices["skill"] = key;
    emit wizardChanged();
}

int Backend::levelMasteryCount() const {
    if (!m_leveling || rules() != "2024" || m_levelClass.isEmpty())
        return 0;
    // As many as the new level has, less those already mastered: one for a
    // Fighter going to level 4, more for one who never chose any.
    const int has = int(Character::masteriesOf(QJsonObject::fromVariantMap(character())).size());
    return std::max(0, Character::masteryCount(m_levelClass, m_classTo) - has);
}

// Weapons with a mastery the character is trained with; those already
// mastered are shown but can't be chosen again.
QVariantList Backend::levelMasteryOptions() const {
    if (levelMasteryCount() == 0)
        return {};
    const QJsonObject c = QJsonObject::fromVariantMap(character());
    QStringList mastered;
    for (const auto &[weapon, mastery] : Character::masteriesOf(c))
        mastered << weapon.toLower();
    const QStringList chosen = m_choices.value("masteries").toStringList();
    QVariantList out;
    for (const QJsonValue &v : Character::rules().value("weapons").toArray()) {
        const QJsonObject w = v.toObject();
        const QString name = w.value("name").toString();
        const QString r = w.value("rules").toString();
        if (w.value("mastery").toString().isEmpty() || (r != "both" && r != "2024") || !Character::proficientWith(c, w))
            continue;
        out << QVariantMap{{"weapon", name}, {"mastery", w.value("mastery")},
                           {"text", Character::rules().value("masteries").toObject().value(w.value("mastery").toString())},
                           {"has", mastered.contains(name.toLower())}, {"chosen", chosen.contains(name)},
                           {"category", w.value("category")}, {"ranged", w.value("ranged")}};
    }
    return out;
}

void Backend::toggleLevelMastery(const QString &weapon) {
    QStringList chosen = m_choices.value("masteries").toStringList();
    if (chosen.removeAll(weapon) == 0) {
        bool allowed = false;
        for (const QVariant &v : levelMasteryOptions())
            allowed = allowed || (v.toMap().value("weapon") == weapon && !v.toMap().value("has").toBool());
        if (!allowed)
            return;
        // At the limit, the newest choice takes the place of the oldest.
        chosen << weapon;
        while (chosen.size() > levelMasteryCount())
            chosen.removeFirst();
    }
    m_choices["masteries"] = chosen;
    emit wizardChanged();
}

void Backend::cancelLevelUp() {
    // The rest of a new character's levels wait on its page.
    m_buildingId.clear();
    ++m_session;
    m_leveling = false;
    m_plan.clear();
    m_steps.clear();
    m_step = 0;
    m_choices.clear();
    emit wizardChanged();
}

void Backend::planArrived(const QVariantMap &plan) {
    m_plan = plan;
    // Without a sheet, the scores are the ones the plugin last read.
    if (m_plan.value("abilities").toMap().isEmpty()) {
        QVariantMap scores;
        const QVariantMap abilities = character().value("stats").toMap().value("abilities").toMap();
        for (const QString &a : kAbilities) {
            const QVariant score = abilities.value(a).toMap().value("score");
            if (score.isValid() && !score.isNull())
                scores[a] = score.toInt();
        }
        m_plan["abilities"] = scores;
    }
    // Without a sheet to read them from, Constitution and what adds to
    // each level's hit points come from the character list.
    if (character().value("pdf").toString().isEmpty() && m_plan.value("hitDie").toInt() > 0) {
        const QJsonObject c = QJsonObject::fromVariantMap(character());
        const QJsonObject derived = Character::derive(c);
        const int con = derived.value("abilities").toObject().value("con").toObject().value("mod").toInt();
        const int extra = Character::hpPerLevel(c);
        const int die = m_plan.value("hitDie").toInt();
        const int gained = std::max(0, m_plan.value("to").toInt() - m_plan.value("from").toInt());
        m_plan["conMod"] = con;
        m_plan["conKnown"] = true;
        m_plan["hpExtraPerLevel"] = extra;
        m_plan["hpAverage"] = std::max(1, die / 2 + 1 + con + extra) * gained;
    }
    // The proficiency bonus follows the character's total level.
    m_plan["profFrom"] = 2 + (std::max(1, m_from) - 1) / 4;
    m_plan["profTo"] = 2 + (std::max(1, m_to) - 1) / 4;
    updateSteps();
    const QString className = m_levelClass;
    if (m_steps.contains("asi"))
        run("feats", {"feats", "-", "--rules", rules()}, [this](const QJsonObject &reply) {
            m_feats = reply.value("feats").toArray().toVariantList();
            emit listsChanged();
        });
    if (m_steps.contains("subclass"))
        run("subclasses", {"subclasses", className, "--rules", rules()}, [this](const QJsonObject &reply) {
            m_subclasses = reply.value("subclasses").toArray().toVariantList();
            emit listsChanged();
        });
    fetchSpells();
    emit wizardChanged();
}

void Backend::updateSteps() {
    const QString was = stepName();
    QStringList steps{QStringLiteral("class")};
    if (!levelSkillKeys().isEmpty())
        steps << "skill";
    if (m_plan.value("hitDie").toInt() > 0)
        steps << "hp";
    for (const QVariant &reminder : m_plan.value("reminders").toList()) {
        const QVariantMap r = reminder.toMap();
        if (r.value("kind") == "asi" && r.value("level").toInt() == m_classTo && !steps.contains("asi"))
            steps << "asi";
    }
    // A subclass picked earlier, but never told to the app, is asked for
    // once, so its later features arrive with their levels.
    const int subclassLevel = m_plan.value("subclassLevel").toInt();
    bool known = false;
    for (const QJsonValue &v : Character::classesOf(QJsonObject::fromVariantMap(character())))
        if (Character::slug(v.toObject().value("name").toString()) == Character::slug(m_levelClass))
            known = !v.toObject().value("subclass").toObject().value("name").toString().isEmpty();
    if (!known && subclassLevel > 0 && m_classTo >= subclassLevel)
        steps << "subclass";
    if (levelMasteryCount() > 0)
        steps << "mastery";
    if (!spellList().isEmpty() && spellMax() > 0)
        steps << "spells";
    steps << "review";
    m_steps = steps;
    m_step = qMax(0, int(steps.indexOf(was)));
}

QString Backend::subclassName() const {
    const QString chosen = m_choices.value("subclass").toMap().value("name").toString();
    if (!chosen.isEmpty())
        return chosen;
    for (const QJsonValue &v : Character::classesOf(QJsonObject::fromVariantMap(character())))
        if (Character::slug(v.toObject().value("name").toString()) == Character::slug(m_levelClass))
            return v.toObject().value("subclass").toObject().value("name").toString();
    return {};
}

QString Backend::spellList() const {
    const QString list = m_plan.value("spellList").toString();
    return list.isEmpty() && thirdCaster(subclassName()) ? QStringLiteral("wizard") : list;
}

int Backend::spellMax() const {
    const int max = m_plan.value("spellMax").toInt();
    if (max > 0 || !thirdCaster(subclassName()))
        return max;
    return m_classTo < 3 ? 0 : m_classTo < 7 ? 1 : m_classTo < 13 ? 2 : m_classTo < 19 ? 3 : 4;
}

void Backend::fetchSpells() {
    const QString list = spellList();
    if (list.isEmpty() || m_spellsFor == list + rules())
        return;
    m_spellsFor = list + rules();
    run("spells", {"spells", list, "--rules", rules()}, [this](const QJsonObject &reply) {
        m_spells = reply.value("spells").toArray().toVariantList();
        emit listsChanged();
    });
}

int Backend::pointsLeft() const {
    const int budget = m_choices.value("asiMode").toString() == "feat" ? 1 : 2;
    int used = 0;
    const QVariantMap asi = m_choices.value("asi").toMap();
    for (auto it = asi.cbegin(); it != asi.cend(); ++it)
        used += it.value().toInt();
    return budget - used;
}

bool Backend::canGoOn() const {
    if (!m_leveling || m_loading.contains("plan") || m_plan.isEmpty())
        return false;
    const QString step = stepName();
    if (step == "hp")
        return m_choices.contains("hp");
    if (step == "asi") {
        if (m_choices.value("asiMode").toString() == "feat")
            return !m_choices.value("feat").toMap().value("name").toString().isEmpty();
        if (pointsLeft() == 0)
            return true;
        // Every score already at 20 leaves nothing to spend.
        const QVariantMap scores = m_plan.value("abilities").toMap();
        const QVariantMap asi = m_choices.value("asi").toMap();
        for (const QString &a : kAbilities)
            if (!scores.contains(a) || scores.value(a).toInt() + asi.value(a).toInt() < 20)
                return false;
        return true;
    }
    if (step == "subclass")
        return m_choices.contains("subclass") && !m_loading.contains("features");
    // Masteries never hold a level-up back: a sheet can name them where the
    // app doesn't read them, and asking for all of them again would be wrong.
    if (step == "skill") {
        // Nothing left to pick when the character has every one already.
        if (m_choices.contains("skill"))
            return true;
        for (const QVariant &v : levelSkillOptions())
            if (!v.toMap().value("has").toBool())
                return false;
        return true;
    }
    if (step == "review")
        return !m_loading.contains("write");
    return true;
}

void Backend::next() {
    if (!canGoOn())
        return;
    if (m_step < m_steps.size() - 1) {
        ++m_step;
        clearError();
        emit wizardChanged();
    } else {
        write();
    }
}

void Backend::back() {
    if (!m_leveling || m_loading.contains("write"))
        return;
    if (m_step == 0) {
        cancelLevelUp();
        return;
    }
    --m_step;
    emit wizardChanged();
}

void Backend::chooseHp(const QString &how) {
    if (!m_leveling || m_plan.value("hitDie").toInt() <= 0)
        return;
    // A roll stands once it's made: rolling first and then taking the
    // average when it came up low isn't how the table plays it.
    if (m_choices.value("hp").toMap().value("how") == "roll")
        return;
    const int die = m_plan.value("hitDie").toInt();
    const int bonus = m_plan.value("conMod").toInt() + m_plan.value("hpExtraPerLevel").toInt();
    QVariantMap hp;
    if (how == "average") {
        hp = {{"how", "average"}, {"gain", m_plan.value("hpAverage").toInt()}};
    } else if (how == "roll") {
        // The operating system's random source, as unpredictable as it gets.
        const int face = int(QRandomGenerator::system()->bounded(1, die + 1));
        hp = {{"how", "roll"},
              {"face", face},
              {"gain", qMax(1, face + bonus)},
              {"dice", QStringLiteral("1d%1%2").arg(die).arg(bonus ? signedNumber(bonus) : QString())}};
    } else {
        return;
    }
    m_choices["hp"] = hp;
    emit wizardChanged();
}

void Backend::setAsiMode(const QString &mode) {
    if (!m_leveling || (mode != "scores" && mode != "feat") || m_choices.value("asiMode") == mode)
        return;
    m_choices["asiMode"] = mode;
    m_choices.remove("asi");
    if (mode == "scores")
        m_choices.remove("feat");
    emit wizardChanged();
}

void Backend::changeAbility(const QString &ability, int delta) {
    if (!m_leveling || !kAbilities.contains(ability) || (delta != 1 && delta != -1))
        return;
    QVariantMap asi = m_choices.value("asi").toMap();
    const int n = asi.value(ability).toInt() + delta;
    const QVariantMap scores = m_plan.value("abilities").toMap();
    if (n < 0 || (delta > 0 && pointsLeft() <= 0)
        || (delta > 0 && scores.contains(ability) && scores.value(ability).toInt() + n > 20))
        return;
    if (n == 0)
        asi.remove(ability);
    else
        asi[ability] = n;
    m_choices["asi"] = asi;
    emit wizardChanged();
}

void Backend::chooseFeat(const QVariantMap &feat) {
    const QString name = feat.value("name").toString().simplified().left(60);
    if (!m_leveling || name.isEmpty())
        return;
    if (m_choices.value("feat").toMap().value("name").toString() == name)
        m_choices.remove("feat");
    else
        m_choices["feat"] = QVariantMap{{"name", name}, {"url", feat.value("url").toString()},
                                        {"category", feat.value("category").toString()}};
    emit wizardChanged();
}

void Backend::chooseSubclass(const QString &nameOrLink) {
    const QString target = nameOrLink.trimmed().left(200);
    if (!m_leveling || target.isEmpty())
        return;
    clearError();
    run("features",
        {"features", target, "--class", m_levelClass, "--rules", rules()},
        [this](const QJsonObject &reply) {
            QVariantMap subclass = reply.value("subclass").toObject().toVariantMap();
            const int level = m_plan.value("subclassLevel").toInt();
            // Chosen at this very level, rather than told to the app late.
            subclass["new"] = m_classFrom < level && m_classTo >= level;
            m_choices["subclass"] = subclass;
            updateSteps();
            fetchSpells();
            emit wizardChanged();
        });
}

void Backend::toggleSpell(const QVariantMap &spell) {
    const QString name = spell.value("name").toString();
    if (!m_leveling || name.isEmpty())
        return;
    QVariantList chosen = m_choices.value("spells").toList();
    for (int i = 0; i < chosen.size(); ++i) {
        if (chosen[i].toMap().value("name").toString() == name) {
            chosen.removeAt(i);
            m_choices["spells"] = chosen;
            emit wizardChanged();
            return;
        }
    }
    if (chosen.size() >= 30 || spell.value("level").toInt() > spellMax())
        return;
    chosen << spell;
    m_choices["spells"] = chosen;
    emit wizardChanged();
}

void Backend::write() {
    if (!m_leveling || m_loading.contains("write") || stepName() != "review" || !canGoOn())
        return;
    // The level-up rewrites the sheet and the list: a backup first.
    backUpIfChanged("levelUp");
    const QVariantMap c = character();
    const QString pdf = c.value("pdf").toString();
    const int gain = m_choices.value("hp").toMap().value("gain").toInt();

    QJsonObject choices;
    const QVariantMap asi = m_choices.value("asi").toMap();
    if (!asi.isEmpty())
        choices["asi"] = QJsonObject::fromVariantMap(asi);
    if (m_choices.value("asiMode") == "feat" && m_choices.contains("feat"))
        choices["feat"] = QJsonObject::fromVariantMap(m_choices.value("feat").toMap());
    if (m_choices.contains("subclass"))
        choices["subclass"] = QJsonObject::fromVariantMap(m_choices.value("subclass").toMap());
    if (!m_choices.value("spells").toList().isEmpty())
        choices["spells"] = QJsonArray::fromVariantList(m_choices.value("spells").toList());
    if (m_choices.contains("skill"))
        choices["skills"] = QJsonArray{m_choices.value("skill").toString()};
    QJsonArray masteries;
    for (const QString &weapon : m_choices.value("masteries").toStringList())
        masteries.append(QJsonObject{{"weapon", weapon},
                                     {"mastery", Character::weapon(weapon, "2024").value("mastery").toString()}});
    if (!masteries.isEmpty())
        choices["masteries"] = masteries;

    if (pdf.isEmpty()) {
        finish(c, {}, {QStringLiteral("no-sheet")});
        return;
    }
    QStringList args{"levelup",  pdf,     "--class", m_levelClass,
                     "--rules",  rules(), "--from",  QString::number(m_classFrom),
                     "--to",     QString::number(m_classTo), "--hp-gain", QString::number(gain)};
    if (c.value("milestone").toBool())
        args << "--milestone";
    else
        args << "--xp" << QString::number(c.value("xp").toInt());
    const QVariantMap hp = c.value("hp").toMap();
    if (hp.value("max").toInt() > 0)
        args << "--hp-current" << QString::number(qBound(0, hp.value("current").toInt() + gain, 9999)) << "--hp-temp"
             << QString::number(qBound(0, hp.value("temp").toInt(), 9999));
    args << "--choices" << QString::fromUtf8(QJsonDocument(choices).toJson(QJsonDocument::Compact));
    // With several classes: the total, and every class for the class box.
    const QJsonObject after = withLevelClass(QJsonObject::fromVariantMap(c));
    if (Character::multiclassed(after))
        args << "--total" << QString::number(m_to) << "--class-text" << Character::classText(after);
    run("write", args, [this, c](const QJsonObject &reply) {
        finish(c, reply.value("written").toObject().toVariantMap(), reply.value("notes").toArray().toVariantList());
    });
}

void Backend::finish(const QVariantMap &c, const QVariantMap &written, const QVariantList &notes) {
    const QString id = c.value("id").toString();
    const QString pdf = c.value("pdf").toString();
    const int to = m_to;
    const int gain = m_choices.value("hp").toMap().value("gain").toInt();
    const QVariantMap subclass = m_choices.value("subclass").toMap();
    const QString feat = m_choices.value("asiMode") == "feat" ? m_choices.value("feat").toMap().value("name").toString()
                                                              : QString();
    const QVariantList spells = m_choices.value("spells").toList();
    const QString skill = m_choices.value("skill").toString();
    const QStringList masteries = m_choices.value("masteries").toStringList();

    const bool saved = saveCharacter(id, [&](QJsonObject &o) {
        // The weapons mastered at this level, kept with the character (the
        // sheet gets them too, so they read back from either).
        if (!masteries.isEmpty()) {
            QJsonObject build = o.value("build").toObject();
            QJsonArray list = build.value("masteries").toArray();
            for (const QString &weapon : masteries)
                if (list.size() < 12)
                    list.append(QJsonObject{{"weapon", weapon},
                                            {"mastery", Character::weapon(weapon, "2024").value("mastery").toString()}});
            build["masteries"] = list;
            o["build"] = build;
        }
        const QJsonObject sub{{"name", subclass.value("name").toString()}, {"url", subclass.value("url").toString()}};
        o = withLevelClass(o, subclass.isEmpty() ? QJsonObject() : sub);
        o["sheetLevel"] = to;
        if (o.value("milestone").toBool() && o.value("level").toInt() < to)
            o["level"] = to;
        if (!feat.isEmpty()) {
            QJsonArray feats = o.value("feats").toArray();
            if (feats.size() < 40)
                feats.append(feat);
            o["feats"] = feats;
        }
        // A new class's skill: a sheet has it ticked; without one, it joins
        // the builder's skills, or the hand-added ones.
        if (!skill.isEmpty() && pdf.isEmpty()) {
            QJsonObject build = o.value("build").toObject();
            if (build.contains("skills")) {
                QJsonArray list = build.value("skills").toArray();
                if (!list.contains(skill))
                    list.append(skill);
                build["skills"] = list;
                o["build"] = build;
            } else {
                QJsonObject extras = o.value("extras").toObject();
                QJsonArray profs = extras.value("profs").toArray();
                profs.append(QJsonObject{{"type", "skill"}, {"name", skill}});
                extras["profs"] = profs;
                o["extras"] = extras;
            }
        }
        QJsonArray known = o.value("spells").toArray();
        for (const QVariant &spell : spells) {
            const QString name = spell.toMap().value("name").toString();
            if (!known.contains(name) && known.size() < 200)
                known.append(name);
        }
        if (!known.isEmpty())
            o["spells"] = known;
        QJsonObject hp = o.value("hp").toObject();
        if (hp.value("max").toInt() > 0) {
            // Tough counts this level and the ones before it; a sheet gets that
            // from sheet.py, and its number is read back below.
            const int toughness = pdf.isEmpty() && !feat.isEmpty()
                                      ? Character::hpPerLevelOfFeat(feat, o.value("rules").toString()) * to
                                      : 0;
            hp["max"] = hp.value("max").toInt() + gain + toughness;
            hp["current"] = hp.value("current").toInt() + gain + toughness;
            o["hp"] = hp;
        }
    });

    m_result = {{"ok", saved},  {"name", c.value("name")}, {"level", to},
                {"notes", notes}, {"pdf", pdf},            {"written", written.size()}};
    m_leveling = false;
    ++m_session;
    m_steps.clear();
    m_choices.clear();
    emit resultChanged();
    emit wizardChanged();
    load();
    // A new character made above level 1 goes on to its next level.
    if (saved && id == m_buildingId && to < m_buildingTo) {
        QTimer::singleShot(0, this, [this, id] {
            if (m_buildingId == id && !m_leveling && character().value("id").toString() == id)
                startLevelUp();
        });
    } else if (id == m_buildingId) {
        m_buildingId.clear();
    }

    // The numbers the plugin rolls with, read back from the sheet just
    // written: an ability increase or a feat can change any of them.
    if (!pdf.isEmpty() && saved)
        run(
            "stats", {"stats", pdf},
            [this, id](const QJsonObject &reply) {
                const QJsonObject stats = reply.value("stats").toObject();
                saveCharacter(id, [&](QJsonObject &o) {
                    o["stats"] = stats;
                    const int max = stats.value("maxHp").toInt();
                    QJsonObject hp = o.value("hp").toObject();
                    if (max > 0 && hp.value("max").toInt() > 0) {
                        hp["current"] = qBound(0, hp.value("current").toInt() + max - hp.value("max").toInt(), max);
                        hp["max"] = max;
                        o["hp"] = hp;
                    }
                });
                load();
            },
            true);
}

void Backend::openSheet() {
    const QString pdf = character().value("pdf").toString();
    if (!pdf.isEmpty() && QFileInfo::exists(pdf))
        QDesktopServices::openUrl(QUrl::fromLocalFile(pdf));
}

void Backend::dismissResult() {
    if (m_result.isEmpty())
        return;
    m_result.clear();
    emit resultChanged();
}

void Backend::setListOpen(bool open) {
    if (open == m_listOpen)
        return;
    m_listOpen = open;
    QSettings(m_settingsPath, QSettings::IniFormat).setValue("window/listOpen", open);
    emit listOpenChanged();
}

void Backend::loadTraits() {
    const QString pdf = character().value("pdf").toString();
    const QString id = character().value("id").toString();
    const QDateTime time = QFileInfo(pdf).lastModified();
    if (pdf.isEmpty() || !QFileInfo::exists(pdf) || (pdf == m_traitsPdf && time == m_traitsTime)
        || m_loading.contains("traits"))
        return;
    run(
        "traits", {"traits", pdf},
        [this, pdf, time, id](const QJsonObject &reply) {
            m_traits = reply.value("sections").toArray().toVariantList();
            m_traitsPdf = pdf;
            m_traitsTime = time;
            emit traitsChanged();
            rememberSheetStyles(id, pdf, reply.value("sections").toArray());
            rememberSheetSubclasses(id, pdf, reply.value("sections").toArray());
            // Asked for another character's while this one was being read.
            if (character().value("pdf").toString() != pdf)
                loadTraits();
        },
        true);
}

// The fighting styles the sheet names, kept with the character so its
// attacks and Armor Class count them, here and in the bar plugin.
void Backend::rememberSheetStyles(const QString &id, const QString &pdf, const QJsonArray &sections) {
    const QStringList found = Character::stylesOnSheet(sections);
    // Most reads find what's already kept: no write, so the bar plugin and
    // the sheet aren't stirred for nothing.
    for (const QVariant &v : std::as_const(m_characters)) {
        const QVariantMap c = v.toMap();
        if (c.value("id").toString() == id
            && c.value("build").toMap().value("sheetStyles").toStringList() == found)
            return;
    }
    bool changed = false;
    const bool saved = saveCharacter(id, [&](QJsonObject &o) {
        if (o.value("pdf").toString() != pdf)
            return;
        QJsonObject build = o.value("build").toObject();
        const QJsonArray now = QJsonArray::fromStringList(found);
        if (build.value("sheetStyles").toArray() == now || (found.isEmpty() && !build.contains("sheetStyles")))
            return;
        if (found.isEmpty())
            build.remove("sheetStyles");
        else
            build["sheetStyles"] = now;
        o["build"] = build;
        changed = true;
    });
    if (saved && changed)
        load();
}

// The subclasses the sheet names, for classes the character has none
// for yet: a sheet imported from D&D Beyond says what was chosen there. One
// already chosen here is never replaced.
void Backend::rememberSheetSubclasses(const QString &id, const QString &pdf, const QJsonArray &sections) {
    const QHash<QString, QString> found = Character::subclassesOnSheet(sections);
    if (found.isEmpty())
        return;
    bool changed = false;
    const bool saved = saveCharacter(id, [&](QJsonObject &o) {
        if (o.value("pdf").toString() != pdf)
            return;
        auto missing = [](const QJsonValue &subclass) { return subclass.toObject().value("name").toString().trimmed().isEmpty(); };
        const QString own = Character::slug(o.value("className").toString());
        if (missing(o.value("subclass")) && found.contains(own)) {
            o["subclass"] = QJsonObject{{"name", found.value(own)}};
            changed = true;
        }
        QJsonObject build = o.value("build").toObject();
        QJsonArray list = build.value("classes").toArray();
        for (int i = 0; i < list.size(); ++i) {
            QJsonObject e = list[i].toObject();
            const QString cls = Character::slug(e.value("name").toString());
            if (!missing(e.value("subclass")) || !found.contains(cls))
                continue;
            // The first class's is the character's own.
            e["subclass"] = cls == own && !missing(o.value("subclass")) ? o.value("subclass") : QJsonObject{{"name", found.value(cls)}};
            list[i] = e;
            changed = true;
        }
        if (changed && !list.isEmpty()) {
            build["classes"] = list;
            o["build"] = build;
        }
    });
    if (saved && changed)
        load();
}

// The character with this level-up's levels in the chosen class: its own
// level raised, or the class added; a subclass chosen goes on that class.
QJsonObject Backend::withLevelClass(QJsonObject o, const QJsonObject &subclass) const {
    QJsonArray list = Character::classesOf(o);
    const int gained = m_classTo - m_classFrom;
    bool found = false;
    for (int i = 0; i < list.size(); ++i) {
        QJsonObject e = list[i].toObject();
        if (Character::slug(e.value("name").toString()) != Character::slug(m_levelClass))
            continue;
        e["level"] = e.value("level").toInt() + gained;
        if (!subclass.isEmpty())
            e["subclass"] = subclass;
        list[i] = e;
        found = true;
    }
    if (!found)
        list.append(QJsonObject{{"name", m_levelClass}, {"level", gained}, {"subclass", subclass}});
    // The first class's subclass stays where it always was.
    const QJsonObject first = list.at(0).toObject();
    if (!first.value("subclass").toObject().isEmpty())
        o["subclass"] = first.value("subclass");
    QJsonObject build = o.value("build").toObject();
    if (list.size() > 1) {
        QJsonArray stored;
        for (const QJsonValue &v : std::as_const(list)) {
            QJsonObject e = v.toObject();
            if (e.value("subclass").toObject().isEmpty())
                e.remove("subclass");
            stored.append(e);
        }
        build["classes"] = stored;
    } else {
        build.remove("classes");
    }
    if (build.isEmpty())
        o.remove("build");
    else
        o["build"] = build;
    int total = 0;
    for (const QJsonValue &v : std::as_const(list))
        total += v.toObject().value("level").toInt();
    o["sheetLevel"] = std::min(20, total);
    return o;
}
