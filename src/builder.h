#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QVariant>

class Backend;

// A new character, one step at a time, without D&D Beyond: the basics,
// species, background, ability scores (standard array, point buy, or 4d6
// rolled here), skills, starting equipment, and level-1 spells, for the 2014
// or the 2024 rules. The result goes into the shared character list.
class Builder : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(QStringList steps READ steps NOTIFY changed)
    Q_PROPERTY(int step READ step NOTIFY changed)
    Q_PROPERTY(QString stepName READ stepName NOTIFY changed)
    Q_PROPERTY(QVariantMap draft READ draft NOTIFY changed)
    Q_PROPERTY(bool canGoOn READ canGoOn NOTIFY changed)
    // Lists for the steps, from the SRD data and the wiki.
    Q_PROPERTY(QVariantList classes READ classes NOTIFY changed)
    Q_PROPERTY(QVariantList species READ species NOTIFY changed)
    Q_PROPERTY(QVariantList backgrounds READ backgrounds NOTIFY changed)
    Q_PROPERTY(QVariantList spells READ spells NOTIFY changed)
    Q_PROPERTY(QVariantMap plan READ plan NOTIFY changed)
    // What follows from the choices so far.
    Q_PROPERTY(QVariantMap scores READ scores NOTIFY changed)
    Q_PROPERTY(int pointsLeft READ pointsLeft NOTIFY changed)
    Q_PROPERTY(int rollsLeft READ rollsLeft NOTIFY changed)
    Q_PROPERTY(QVariantMap bonusRule READ bonusRule NOTIFY changed)
    Q_PROPERTY(QVariantMap skillRule READ skillRule NOTIFY changed)
    Q_PROPERTY(int hp READ hp NOTIFY changed)
    Q_PROPERTY(QVariantMap preview READ preview NOTIFY changed)
    // A species or background of one's own looked up on the D&D 5e Wiki:
    // {species: "", "searching", "found", "missing" or "offline", background: …}.
    Q_PROPERTY(QVariantMap lookups READ lookups NOTIFY changed)

public:
    explicit Builder(Backend *backend, QObject *parent = nullptr);

    bool active() const { return m_active; }
    QStringList steps() const;
    // The fighting styles the drafted class chooses from in its rules.
    Q_INVOKABLE QStringList styleChoices() const;
    int step() const { return m_step; }
    QString stepName() const { return steps().value(m_step); }
    QVariantMap draft() const { return m_draft.toVariantMap(); }
    bool canGoOn() const;
    QVariantList classes() const;
    QVariantList species() const;
    QVariantList backgrounds() const;
    QVariantList spells() const { return m_spells; }
    QVariantMap plan() const { return m_plan; }
    QVariantMap lookups() const { return m_lookups; }
    QVariantMap scores() const;
    int pointsLeft() const;
    // Ability scores may be rolled this many times, each roll replacing the
    // last, as many tables allow (the phone app's rules.py the same).
    static constexpr int kMaxRolls = 3;
    int rollsUsed() const;
    int rollsLeft() const { return kMaxRolls - rollsUsed(); }
    QVariantMap bonusRule() const;
    QVariantMap skillRule() const;
    int hp() const;
    QVariantMap preview() const;

    Q_INVOKABLE void start();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void next();
    Q_INVOKABLE void back();
    // name, player, alignment, rules, className, milestone, species,
    // speciesName (a species of one's own), background, backgroundName,
    // method (array, pointbuy, roll), kit (kit, gold).
    Q_INVOKABLE void set(const QString &key, const QVariant &value);
    // ← and → on an ability: swaps values in an array or roll, buys points.
    Q_INVOKABLE void changeScore(const QString &ability, int delta);
    // A score typed in, for scores rolled with the table's own dice
    // (method "manual"), kept within kManualLow to kManualHigh.
    Q_INVOKABLE void setScore(const QString &ability, const QString &value);
    static constexpr int kManualLow = 3;
    static constexpr int kManualHigh = 18;
    Q_INVOKABLE void changeBonus(const QString &ability, int delta);
    Q_INVOKABLE void roll();
    Q_INVOKABLE void toggleSkill(const QString &skill);
    Q_INVOKABLE void toggleSpell(const QVariantMap &spell);
    // Looks the typed species or background up on the D&D 5e Wiki.
    Q_INVOKABLE void lookup(const QString &kind);
    // A species or background from the catalogs, read from where it's listed.
    Q_INVOKABLE void pickEntry(const QString &kind, const QVariantMap &entry);
    // Saves the character; returns its id, or "" when it couldn't be.
    Q_INVOKABLE QString create();

    // The parts that make the character, for create() and the preview.
    QJsonObject character() const;

signals:
    void changed();

private:
    QJsonObject classData() const;
    QJsonObject speciesData() const;
    QJsonObject backgroundData() const;
    // A background without its own skills: the player picks two.
    bool ownBackground() const;
    QStringList fixedSkills() const;
    void resetScores();
    void fetchClass();

    Backend *m_backend;
    bool m_active = false;
    int m_step = 0;
    QJsonObject m_draft;
    QVariantList m_spells;
    QVariantMap m_plan;
    QString m_fetchedFor;
    QVariantMap m_lookups;
};
