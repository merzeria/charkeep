#pragma once

#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QObject>

#include "filepicker.h"
#include <QStringList>
#include <QDateTime>
#include <QTimer>
#include <QVariant>
#include <functional>

// The characters the Character Keeper bar plugin keeps, and a level-up for one of
// them: the plan from the class table on the wiki, the player's choices one
// step at a time, and the write to the character's sheet through sheet.py.
class Encounter;
class SessionLog;
class Settings;
class QPainter;
class QRectF;

class Updates;

class SyncServer;
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList characters READ characters NOTIFY charactersChanged)
    Q_PROPERTY(int current READ current WRITE setCurrent NOTIFY currentChanged)
    Q_PROPERTY(QVariantMap character READ character NOTIFY currentChanged)
    Q_PROPERTY(QVariantMap picturePrompts READ picturePrompts NOTIFY picturePromptsChanged)
    // The party and the fight at the table: see encounter.h.
    Q_PROPERTY(QObject *encounter READ encounterObject CONSTANT)
    // What happened, session by session: see sessionlog.h.
    Q_PROPERTY(QObject *sessionLog READ sessionLogObject CONSTANT)
    // The app's settings: see settings.h.
    Q_PROPERTY(QObject *settings READ settingsObject CONSTANT)
    // Whether a newer Character Keeper is out (updates.cpp).
    Q_PROPERTY(QObject *updates READ updatesObject CONSTANT)
    // Syncing with SailSheet on a phone, over the home network.
    Q_PROPERTY(QObject *phoneSync READ phoneSyncObject CONSTANT)
    Q_PROPERTY(QString defaultPictureStyle READ defaultPictureStyle CONSTANT)
    Q_PROPERTY(int targetLevel READ targetLevel NOTIFY currentChanged)
    // A new character made above level 1: the level its level-ups run to.
    Q_PROPERTY(int buildingTo READ buildingTo NOTIFY wizardChanged)
    Q_PROPERTY(int xpNeeded READ xpNeeded NOTIFY currentChanged)
    Q_PROPERTY(bool storeMissing READ storeMissing NOTIFY charactersChanged)

    Q_PROPERTY(bool leveling READ leveling NOTIFY wizardChanged)
    Q_PROPERTY(QVariantMap plan READ plan NOTIFY wizardChanged)
    Q_PROPERTY(QStringList steps READ steps NOTIFY wizardChanged)
    Q_PROPERTY(int step READ step NOTIFY wizardChanged)
    Q_PROPERTY(QString stepName READ stepName NOTIFY wizardChanged)
    Q_PROPERTY(QVariantMap choices READ choices NOTIFY wizardChanged)
    Q_PROPERTY(int pointsLeft READ pointsLeft NOTIFY wizardChanged)
    Q_PROPERTY(int spellMax READ spellMax NOTIFY wizardChanged)
    Q_PROPERTY(bool canGoOn READ canGoOn NOTIFY wizardChanged)
    Q_PROPERTY(QVariantList subclasses READ subclasses NOTIFY listsChanged)
    Q_PROPERTY(QVariantList feats READ feats NOTIFY listsChanged)
    Q_PROPERTY(QVariantList spells READ spells NOTIFY listsChanged)
    Q_PROPERTY(QStringList loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QVariantMap result READ result NOTIFY resultChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

    // The current character's numbers, from its build, equipment and sheet.
    Q_PROPERTY(QVariantMap derived READ derived NOTIFY currentChanged)
    Q_PROPERTY(QVariantMap catalog READ catalog CONSTANT)
    Q_PROPERTY(QString guideUrl READ guideUrl NOTIFY currentChanged)
    // What a sheet write or a new character just did, until dismissed.
    Q_PROPERTY(QVariantMap notice READ notice NOTIFY noticeChanged)
    // Whether the character list beside the page is shown; remembered.
    Q_PROPERTY(bool listOpen READ listOpen WRITE setListOpen NOTIFY listOpenChanged)
    // The sheet's Features & Traits, as sections of features to read, and the
    // sheet they were read from (they're for the current character only when
    // that's its sheet).
    Q_PROPERTY(QVariantList traits READ traits NOTIFY traitsChanged)
    Q_PROPERTY(QString traitsPdf READ traitsPdf NOTIFY traitsChanged)
    // The spells on the current character's sheet, by level, with how they
    // cast and the slots the sheet gives ({spells, casting, slots}), and the
    // sheet they were read from.
    Q_PROPERTY(QVariantMap spellbook READ spellbook NOTIFY spellbookChanged)
    Q_PROPERTY(QString spellbookPdf READ spellbookPdf NOTIFY spellbookChanged)
    // The class's spell list on the wiki, for adding one, and for the level
    // of a spell known only by name.
    Q_PROPERTY(QString levelClass READ levelClass NOTIFY wizardChanged)
    Q_PROPERTY(QVariantList classSpells READ classSpells NOTIFY spellbookChanged)
    // What spells do, by name, as they're looked up: {kind, time, range,
    // components, duration, text, url}, or {missing: true}.
    Q_PROPERTY(QVariantMap spellTexts READ spellTexts NOTIFY spellTextsChanged)
    // The D&D 5e Wiki's magic items, once asked for.
    // Species, backgrounds and magic items from the wikis and Open5e, by
    // kind and rules ("items-2024"), fetched when first searched.
    Q_PROPERTY(QVariantMap catalogs READ catalogs NOTIFY catalogsChanged)
    // Where the characters are kept, and their backups (backups.cpp).
    Q_PROPERTY(QString dataFolder READ dataFolder CONSTANT)
    Q_PROPERTY(bool dataFolderIsDefault READ dataFolderIsDefault CONSTANT)
    // Given by CHARKEEP_STORE: not changed in Settings.
    Q_PROPERTY(bool dataFolderFixed READ dataFolderFixed CONSTANT)
    Q_PROPERTY(QVariantList backups READ backups NOTIFY backupsChanged)
    // Trying the app on the sample party, in a folder of its own.
    Q_PROPERTY(bool sample READ sample CONSTANT)
    // A folder chosen and waiting to be confirmed: {path, mode: "copy" or
    // "use", characters}, or empty.
    Q_PROPERTY(QVariantMap pendingFolder READ pendingFolder NOTIFY dataNoteChanged)
    // What the last backup, restore or move came to: {kind, ...}, or empty.
    Q_PROPERTY(QVariantMap dataNote READ dataNote NOTIFY dataNoteChanged)

public:
    // Tests pass a temp store and a fake helper; the app uses the plugin's
    // store and the sheet.py compiled into it.
    explicit Backend(const QString &storePath = {}, const QStringList &helper = {}, QObject *parent = nullptr);

    static QString defaultStorePath();
    // Copies the list from its old hidden place, once.
    static void moveOldStore(const QString &from, const QString &to);
    // A sheet's path as the rest of the app uses it, and as it is saved.
    QString absolutePdf(const QString &pdf) const;
    QString portablePdf(const QString &pdf) const;
    static int levelForXp(int xp);
    static int xpForLevel(int level);

    QVariantList characters() const { return m_characters; }
    // The stored character with this id, or the current one for an empty id.
    QVariantMap characterWithId(const QString &id) const;
    Encounter *encounter() const { return m_encounter; }
    QObject *encounterObject() const;
    SessionLog *sessionLog() const { return m_log; }
    QObject *sessionLogObject() const;
    Settings *settings() const { return m_settings; }
    QObject *settingsObject() const;
    int current() const { return m_current; }
    void setCurrent(int index);
    QVariantMap character() const;
    int targetLevel() const;
    int xpNeeded() const;
    bool storeMissing() const { return m_storeMissing; }

    bool leveling() const { return m_leveling; }
    QVariantMap plan() const { return m_plan; }
    QStringList steps() const { return m_steps; }
    int step() const { return m_step; }
    QString stepName() const { return m_steps.value(m_step); }
    QVariantMap choices() const { return m_choices; }
    int pointsLeft() const;
    int spellMax() const;
    bool canGoOn() const;
    QVariantList subclasses() const { return m_subclasses; }
    QVariantList feats() const { return m_feats; }
    QVariantList spells() const { return m_spells; }
    QStringList loading() const { return m_loading; }
    QVariantMap catalogs() const { return m_catalogs; }
    // Why the last quiet job failed, for its caller to say.
    QString quietError() const { return m_quietError; }
    QVariantMap result() const { return m_result; }
    QString error() const { return m_error; }
    QVariantMap derived() const;
    QVariantMap catalog() const;
    QString guideUrl() const;
    QVariantMap notice() const { return m_notice; }
    // Where fresh sheets are saved: ~/Documents/CharKeep.
    void setSheetFolder(const QString &folder) { m_sheetFolder = folder; }
    static QString guideFor(const QString &className, const QString &rules);
    // sheet.py for others, such as the builder: `done` gets a good reply,
    // and a failure shows in the window.
    // `quiet` jobs fail without the window's error banner: what they bring
    // is optional, and the caller says so itself where it matters.
    void runHelper(const QString &job, const QStringList &args, std::function<void(const QJsonObject &)> done,
                   bool quiet = false) {
        run(job, args, std::move(done), true, quiet);
    }

    Q_INVOKABLE void selectId(const QString &id);
    Q_INVOKABLE void startLevelUp();
    Q_INVOKABLE void cancelLevelUp();
    Q_INVOKABLE void next();
    Q_INVOKABLE void back();
    Q_INVOKABLE void chooseHp(const QString &how);
    Q_INVOKABLE void setAsiMode(const QString &mode);
    Q_INVOKABLE void changeAbility(const QString &ability, int delta);
    Q_INVOKABLE void chooseFeat(const QVariantMap &feat);
    Q_INVOKABLE void chooseSubclass(const QString &nameOrLink);
    Q_INVOKABLE void toggleSpell(const QVariantMap &spell);
    Q_INVOKABLE void write();
    Q_INVOKABLE void openSheet();
    Q_INVOKABLE void dismissResult();
    Q_INVOKABLE void clearError();

    // Equipment, saved to the list at once. `entry` has a kind (weapon,
    // armor, shield, gear, magic) and a name; a custom weapon or item brings
    // its own numbers.
    Q_INVOKABLE void addEquipment(const QVariantMap &entry);
    // kind: weapon, armor, shield, item, magic; what: magic (by amount),
    // proficient (toggles), qty (by amount), attune (toggles), remove.
    Q_INVOKABLE void changeEquipment(const QString &kind, int index, const QString &what, int amount = 0);
    Q_INVOKABLE void setCoin(const QString &coin, int value);
    // Whether the table counts ammunition (the bar plugin spends it), and
    // how much of a kind is carried.
    Q_INVOKABLE void setCountAmmo(bool on);
    Q_INVOKABLE void setAmmo(const QString &kind, int value);
    Q_INVOKABLE void changeAcBonus(int amount);
    // Bonuses, feats, proficiencies and traits added by hand.
    Q_INVOKABLE void loadCatalog(const QString &kind, const QString &rules);
    Q_INVOKABLE void addCatalogItem(const QVariantMap &entry);
    Q_INVOKABLE void changeBonus(const QString &key, int amount);
    Q_INVOKABLE void addExtra(const QVariantMap &entry);
    Q_INVOKABLE void removeExtra(const QString &kind, int index);
    // A feature of the character's own, with what it does: added at index
    // -1, or replacing the one at index. Kept with the traits B adds, so the
    // two pages agree. "" when saved; otherwise "name", "exists" or "full".
    Q_INVOKABLE QString saveFeature(int index, const QVariantMap &feature);
    // A feature on the sheet left out of the Features page (or back in). The
    // sheet itself isn't changed: D&D Beyond's layout would be lost.
    Q_INVOKABLE void hideFeature(const QString &name, bool hidden);
    Q_INVOKABLE void toggleStyle(const QString &name);
    Q_INVOKABLE void writeEquipment();
    Q_INVOKABLE void makeSheet();
    // A printable character card for the table: see card.cpp.
    Q_INVOKABLE void makeCard();
    QVariantMap cardData(const QVariantMap &c, const QVariantMap &appearance) const;
    static void paintCard(QPainter &p, const QRectF &page, double mm, const QVariantMap &card);
    // Spell cards for these spells (the Spells page's rows): see spellcards.cpp.
    Q_INVOKABLE void makeSpellCards(const QVariantList &spells);
    static QVariantList spellCardsFrom(const QVariantList &spells, double mm);
    static void paintSpellCard(QPainter &p, const QRectF &card, double mm, const QVariantMap &c);
    Q_INVOKABLE void openGuide();
    Q_INVOKABLE void openNoticeFile();
    Q_INVOKABLE void dismissNotice();
    // A character from the builder; returns its id, or "" when it couldn't
    // be saved.
    Q_INVOKABLE QString addCharacter(const QVariantMap &character);

    // At the table, as the bar plugin does it: XP ("300" adds, "-50" takes
    // away, "=6500" sets) or, for milestone levelling, a level ("4", "+1");
    // hit points ("7" is damage, "+5" heals, "t5" temporary, "=30" sets,
    // "max 40"); a long rest. Each is saved at once and written to the
    // sheet, hit points a moment after the last change. False when the text
    // isn't one of those.
    Q_INVOKABLE bool giveXp(const QString &text);
    // `who` is a character's id; empty means the current character.
    Q_INVOKABLE bool changeHp(const QString &text, const QString &who = QString());
    Q_INVOKABLE void longRest();
    // A short rest: spends this many hit dice, rolled here, or totalling
    // `rolled` when the player rolled them at the table; and brings back
    // what a short rest does.
    Q_INVOKABLE void shortRest(int dice, int rolled = -1);
    // Uses one of a class resource, or with a negative count gives it back.
    Q_INVOKABLE void useResource(const QString &name, int count = 1);
    // A resource of the character's own; one the rules know (Grit) needs
    // only its name. Returns "" or what was wrong.
    Q_INVOKABLE QString addResource(const QString &name, int max, const QString &recharge);
    Q_INVOKABLE void removeResource(const QString &name);
    // Death saves at 0 hit points: a d20 rolled here, or the player's roll
    // at the table. 10 or more is a success, a 1 two failures, a 20 brings
    // the character back with 1 hit point. Returns {roll, outcome: success,
    // failure, two, revived; successes, failures, stable, dead}, or an empty
    // map when the character isn't at 0.
    Q_INVOKABLE QVariantMap rollDeathSave(int roll = -1);
    // Marks a success or a failure by hand, or takes one back (count -1).
    Q_INVOKABLE void markDeathSave(bool success, int count = 1);
    // Conditions (Poisoned, Prone) on or off, and the level of exhaustion.
    Q_INVOKABLE void toggleCondition(const QString &name, const QString &who = QString());
    // What the character is concentrating on (a spell's name), or "" when
    // they aren't. Kept with their conditions, so it outlasts the fight.
    Q_INVOKABLE void setConcentration(const QString &spell, const QString &who = QString());
    Q_INVOKABLE void setExhaustion(int level);
    // What the rules say about a resource by name, for this character:
    // {max, recharge}, or empty.
    Q_INVOKABLE QVariantMap knownResource(const QString &name) const;
    // A character from their PDF sheet, picked in the desktop's file chooser.
    // The sheet is copied into the list's folder and the copy is the one
    // written to; the original is left as it was.
    Q_INVOKABLE void addFromPdf();
    Q_INVOKABLE void importPdf(const QString &path);
    // A character as one file to give someone, and one given (share.cpp).
    Q_INVOKABLE void shareCharacter(const QString &id = QString());
    bool importShared(const QString &path);
    // What the app was opened with, or handed by a second start: a shared
    // character's file (a path or a file:// URL), added; false for anything
    // else, such as a character's id.
    static QString sharedFile(const QString &argument);
    bool openArgument(const QString &argument);
    void setFilePicker(FilePicker *picker);
    static QVariantMap applyXpInput(const QString &text, int current);
    static QVariantMap applyLevelInput(const QString &text, int current);
    static QVariantMap applyHpInput(const QString &text, const QVariantMap &hp);

    Updates *updates() const { return m_updates; }
    // Reads again, once, the sheets of 2024 characters whose numbers predate
    // weapon mastery.
    void refreshOldStats();
    QObject *updatesObject() const;
    QObject *phoneSyncObject() const;
    SyncServer *phoneSync() const { return m_phoneSync; }
    QString dataFolder() const;
    bool dataFolderIsDefault() const;
    bool dataFolderFixed() const { return m_storeFixed; }
    QVariantList backups() const { return m_backups; }
    QVariantMap pendingFolder() const { return m_pendingFolder; }
    QVariantMap dataNote() const { return m_dataNote; }
    // A backup now, unless nothing changed since the last; the app calls it
    // as it starts, and every two hours while it runs.
    void startAutoBackups();
    QString backUpIfChanged(const QString &reason);
    Q_INVOKABLE void backUpNow();
    // Backs up what's there now, then puts the backup back.
    Q_INVOKABLE void restoreBackup(const QString &name);
    Q_INVOKABLE void openDataFolder();
    // The desktop's folder chooser; then pendingFolder asks to confirm.
    Q_INVOKABLE void chooseDataFolder();
    void dataFolderChosen(const QString &path);
    Q_INVOKABLE void confirmDataFolder();
    Q_INVOKABLE void cancelDataFolder();
    Q_INVOKABLE void dismissDataNote();
    bool sample() const;
    // The sample party in its own folder, then the app starts again on it;
    // leaving goes back to the user's own folder, and the sample folder is
    // removed as the app starts there.
    Q_INVOKABLE void startSample();
    Q_INVOKABLE void leaveSample();
    QString sampleFolder() const { return m_sampleFolder; }
    // How many backups are kept.
    static constexpr int kBackupsKept = 20;

    bool listOpen() const { return m_listOpen; }
    QString storePath() const { return m_storePath; }
    QVariantList traits() const { return m_traits; }
    QString traitsPdf() const { return m_traitsPdf; }
    // Reads them for the current character, unless they're read already and
    // the sheet hasn't changed since.
    Q_INVOKABLE void loadTraits();
    // The character's pictures (pictures.cpp): a portrait, a full picture,
    // and the portrait's round crop.
    Q_INVOKABLE void choosePicture(const QString &kind);
    Q_INVOKABLE bool setPicture(const QString &kind, const QUrl &url);
    Q_INVOKABLE void setPortraitCrop(double x, double y, double size);
    Q_INVOKABLE void removePicture(const QString &kind);
    // File URLs for a stored character's pictures, as its list entry has them.
    QVariantMap picturesOf(const QVariantMap &c) const;
    // A prompt for an image generator: the portrait's or the full picture's.
    Q_INVOKABLE void loadAppearance();
    Q_INVOKABLE void setPictureNotes(const QString &notes, const QString &style);
    Q_INVOKABLE void copyText(const QString &text);
    QVariantMap picturePrompts() const;
    static QString picturePrompt(const QVariantMap &c, const QVariantMap &appearance, bool full);
    static QString defaultPictureStyle();
    // The level-up's first step: which class gains the levels. Each option
    // is {name, level, own, chosen, missing: abilities short of 13}.
    Q_INVOKABLE void chooseLevelClass(const QString &name);
    Q_INVOKABLE QVariantList levelClassOptions() const;
    Q_INVOKABLE QVariantList levelSkillOptions() const;
    Q_INVOKABLE void chooseLevelSkill(const QString &key);
    // Weapon Mastery (2024 rules): how many more weapons this level masters,
    // the weapons to choose from, and choosing one or not.
    Q_INVOKABLE int levelMasteryCount() const;
    Q_INVOKABLE QVariantList levelMasteryOptions() const;
    Q_INVOKABLE void toggleLevelMastery(const QString &weapon);
    // "Fighter 3 / Wizard 2", or "Fighter 5": the classes and their levels.
    Q_INVOKABLE QString classLine(const QVariantMap &c) const;

    QVariantMap spellbook() const { return m_spellbook; }
    QString spellbookPdf() const { return m_spellbookPdf; }
    QVariantList classSpells() const { return m_classSpells; }
    QString levelClass() const { return m_levelClass; }
    int buildingTo() const { return m_buildingId == m_levelingId && m_leveling ? m_buildingTo : 0; }
    QVariantMap spellTexts() const { return m_spellTexts; }
    // The sheet's spells and the class's list, for the current character.
    Q_INVOKABLE void loadSpellbook();
    // What a spell does, from the wiki; kept once found.
    Q_INVOKABLE void loadSpell(const QString &name);
    // Casts a spell of this level with a slot of slotLevel (0: a cantrip or
    // a ritual, no slot; -1: the warlock's pact slot). "" when cast,
    // "no-slot" when there's none of that level left.
    // `name` is for the session log.
    Q_INVOKABLE QString castSpell(int spellLevel, int slotLevel, const QString &name = QString());
    // Uses slots of a level by hand, or gives them back with a negative
    // count; level -1 is the pact slots.
    Q_INVOKABLE void useSlot(int level, int count = 1);
    // The spells prepared today, by name, as the page lists them.
    Q_INVOKABLE void setPrepared(const QStringList &names);
    // A spell of the character's own, from the class list or by hand:
    // {name, level, school, time, range, duration, components}. "" when
    // added; otherwise "name", "exists" or "full".
    Q_INVOKABLE QString addSpell(const QVariantMap &spell);
    Q_INVOKABLE void removeSpell(int index);
    void setListOpen(bool open);

signals:
    void picturePromptsChanged();
    void listOpenChanged();
    void traitsChanged();
    void spellbookChanged();
    void spellTextsChanged();
    void charactersChanged();
    void currentChanged();
    void wizardChanged();
    void listsChanged();
    void loadingChanged();
    void catalogsChanged();
    void resultChanged();
    void errorChanged();
    void noticeChanged();
    void backupsChanged();
    void dataNoteChanged();
    // The data folder changed: the app starts again on the new one.
    void restartWanted();

private:
    void rememberSheetStyles(const QString &id, const QString &pdf, const QJsonArray &sections);
    QString picturesFolder() const;
    QString pictureFile(const QString &id, const QString &stored) const;
    void removePictureFile(const QString &id, const QString &stored);
    QString makeToken(const QString &id, const QString &file, const QJsonObject &crop);
    void rememberSheetSubclasses(const QString &id, const QString &pdf, const QJsonArray &sections);
    void load();
    void watch();
    bool saveCharacter(const QString &id, const std::function<void(QJsonObject &)> &change);
    // Runs sheet.py with these arguments; `done` gets its reply when it
    // succeeds. A reply for a level-up that has since been cancelled is
    // dropped unless `always` is set.
    void run(const QString &job, const QStringList &args, std::function<void(const QJsonObject &)> done,
             bool always = false, bool quiet = false);
    void setLoading(const QString &job, bool on);
    void fail(const QString &code);
    void planArrived(const QVariantMap &plan);
    void updateSteps();
    void fetchSpells();
    QString rules() const;
    QString subclassName() const;
    QString spellList() const;
    void finish(const QVariantMap &character, const QVariantMap &written, const QVariantList &notes);
    bool editEquipment(const std::function<bool(QJsonObject &equipment, QJsonObject &character)> &change);
    void setNotice(const QVariantMap &notice);
    void storeStats(const QString &id, const QJsonObject &stats);
    // Saves a new character under a fresh id made from its name; "" when
    // the list couldn't take it.
    QString insertCharacter(QJsonObject character);
    // XP, level and hit points onto characters' sheets, one write at a time.
    void queueSheetWrite(const QString &id, bool soon);
    void flushSheetWrites();

    QString m_storePath;
    Encounter *m_encounter = nullptr;
    SessionLog *m_log = nullptr;
    Settings *m_settings = nullptr;
    // This computer's window settings: in the config folder, or beside a
    // list given by path (a test's, or CHARKEEP_STORE's), never the user's.
    QString m_settingsPath;
    bool m_listOpen = true;
    QVariantList m_traits;
    QString m_traitsPdf;
    QDateTime m_traitsTime;
    QVariantMap m_spellbook;
    QString m_spellbookPdf;
    QDateTime m_spellbookTime;
    QVariantList m_classSpells;
    QString m_classSpellsFor;
    QHash<QString, QVariantList> m_classSpellsByList;
    QList<QPair<QString, QString>> m_classSpellOwners;   // each list and the class it's for, in order
    QStringList levelSkillKeys() const;
    void mergeClassSpells();
    QVariantMap m_spellTexts;
    QStringList m_spellLookups;
    QStringList m_helper;
    QFileSystemWatcher m_watcher;
    QTimer m_reload;
    QVariantList m_characters;
    int m_current = -1;
    bool m_storeMissing = false;

    int m_session = 0;
    bool m_leveling = false;
    QString m_levelingId;
    int m_from = 0;
    int m_to = 0;
    // The class the level-up's levels go to, and its own levels.
    QString m_levelClass;
    int m_classFrom = 0;
    int m_classTo = 0;
    QString m_buildingId;
    int m_buildingTo = 0;
    void requestPlan();
    QJsonObject withLevelClass(QJsonObject o, const QJsonObject &subclass = {}) const;
    QVariantMap m_plan;
    QStringList m_steps;
    int m_step = 0;
    QVariantMap m_choices;
    QVariantList m_subclasses;
    QVariantList m_feats;
    QVariantList m_spells;
    QString m_spellsFor;
    QStringList m_loading;
    QVariantMap m_catalogs;
    QString m_quietError;
    QVariantMap m_result;
    QString m_error;
    QVariantMap m_notice;
    QString m_sheetFolder;
    FilePicker *m_picker = nullptr;
    // What the open file chooser is for: "portrait" or "full", or a sheet.
    QString m_pickFor;
    bool m_storeFixed = false;
    QString m_sampleFolder;
    Updates *m_updates = nullptr;
    SyncServer *m_phoneSync = nullptr;
    QVariantList m_backups;
    QVariantMap m_pendingFolder;
    QVariantMap m_dataNote;
    QTimer m_autoBackup;
    void setDataNote(const QVariantMap &note);
    void refreshBackups();
    void writeCard(const QString &id, const QVariantMap &appearance);
    void writeSpellCards(const QString &id, const QVariantList &spells, const QJsonObject &texts);
    // How the current character's sheet describes them, for the prompt.
    QString m_appearanceId;
    QVariantMap m_appearance;
    QTimer m_sheetWrite;
    QStringList m_sheetWrites;
};
