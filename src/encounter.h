#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QVariant>
#include <functional>

class Backend;

// A fight at the table: the party and the monsters in initiative order,
// whose turn it is and which round. The party's hit points and conditions
// are the characters' own, changed through the backend so the sheet and
// the bar plugin follow; a monster keeps its own. Kept in encounter.json
// beside the character list, so a fight outlives the window:
//
//   {"version": 1, "round": 2, "turn": "m3", "next": 5,
//    "combatants": [
//      {"key": "p1", "kind": "pc", "id": "gunnar", "init": 17},
//      {"key": "m3", "kind": "monster", "name": "Goblin 1", "init": 12, "bonus": 2,
//       "ac": 15, "hp": {"max": 7, "current": 7, "temp": 0}, "conditions": ["Prone"],
//       "type": "Humanoid", "dice": "2d6"}]}
//
// The bar plugin never reads it.
class Encounter : public QObject {
    Q_OBJECT
    // In turn order, each with what the table needs to see: name, initiative
    // (or none yet), hit points, armour class, conditions; a character's from
    // the list as it is now.
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    // 0 before the fight starts.
    Q_PROPERTY(int round READ round NOTIFY changed)
    // The key of the combatant whose turn it is, or "".
    Q_PROPERTY(QString turn READ turn NOTIFY changed)
    Q_PROPERTY(bool hasMonsters READ hasMonsters NOTIFY changed)
    // Open5e's creatures for the rules last asked for.
    Q_PROPERTY(QVariantList monsters READ monsters NOTIFY monstersChanged)
    // Monsters' stat blocks, by their Open5e key, as they arrive.
    Q_PROPERTY(QVariantMap blocks READ blocks NOTIFY blocksChanged)
    // The last group roll: what, the DC, and each one's roll.
    Q_PROPERTY(QVariantMap group READ group NOTIFY groupChanged)
    // A reminder after damage, such as a concentration save; "" otherwise.
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)

public:
    // `roll(sides)` gives 1..sides; tests pass their own.
    Encounter(Backend *backend, const QString &path, QObject *parent = nullptr);

    QVariantList rows() const;
    int round() const { return m_round; }
    QString turn() const { return m_turn; }
    bool hasMonsters() const;
    QVariantList monsters() const { return m_monsters; }
    QVariantMap blocks() const { return m_blocks; }
    QVariantMap group() const { return m_group; }
    QString notice() const { return m_notice; }

    // Every character in the list who isn't in the fight yet.
    Q_INVOKABLE void addParty();
    // A monster, or several: name, count (1-20), ac, hp ("7", or dice such
    // as "2d6+2" rolled for each), init (the bonus), type. Returns "" or what
    // was wrong: "name", "hp", "full".
    Q_INVOKABLE QString addMonster(const QVariantMap &monster);
    // "17" sets the initiative, "" clears it.
    Q_INVOKABLE bool setInitiative(const QString &key, const QString &text);
    // d20 plus the bonus, for everyone without an initiative yet.
    Q_INVOKABLE void rollInitiative();
    // Rolls what's missing, then round 1 at the top of the order.
    Q_INVOKABLE void start();
    // The next turn, past monsters at 0 hit points; the round goes up at the
    // top of the order.
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    // Hit points as the overview takes them: "7" damage, "+5" heals, "t5", "=30", "max 40".
    Q_INVOKABLE bool changeHp(const QString &key, const QString &text);
    Q_INVOKABLE void toggleCondition(const QString &key, const QString &name);
    Q_INVOKABLE void remove(const QString &key);
    // The monsters leave, initiative is cleared and the round goes back to 0.
    Q_INVOKABLE void end();
    Q_INVOKABLE void loadMonsters(const QString &rules);
    // Fetches the stat block of every monster in the fight that has one
    // and isn't here yet.
    Q_INVOKABLE void loadBlocks();
    // What someone is concentrating on: a character's is their own.
    Q_INVOKABLE void setConcentration(const QString &key, const QString &spell);
    // Everyone of `who` ("party", "monsters" or "everyone") rolls `what`:
    // "save:dex", "check:stealth" (a skill) or "check:str" (an ability).
    // `dc` 0 rolls without one; `mode` is "normal", "adv" or "dis".
    Q_INVOKABLE void groupRoll(const QString &what, const QString &who, int dc, const QString &mode);
    Q_INVOKABLE void clearGroup();
    Q_INVOKABLE void clearNotice();
    // d20 plus the bonus, with a monster's action's damage: "1d10+4".
    Q_INVOKABLE QVariantMap rollDice(const QString &notation);

    void setRoller(std::function<int(int)> roll) { m_roll = std::move(roll); }
    // "2d6+2" rolled, or a plain number; -1 for anything else.
    static int rollHp(const QString &text, const std::function<int(int)> &roll);

    // Reads the file again, after a backup was put back.
    void reload() {
        load();
        emit changed();
    }

signals:
    void changed();
    void monstersChanged();
    void blocksChanged();
    void groupChanged();
    void noticeChanged();

private:
    void load();
    void save();
    void commit();
    QVariantMap row(const QJsonObject &o) const;
    QList<QVariantMap> ordered() const;
    int bonusOf(const QJsonObject &o) const;
    void step(int by);

    Backend *m_backend;
    QString m_path;
    QJsonArray m_list;
    int m_round = 0;
    QString m_turn;
    int m_next = 1;
    QVariantList m_monsters;
    QVariantMap m_blocks;
    QStringList m_blocksAsked;
    QVariantMap m_group;
    QString m_notice;
    // A combatant's bonus to a save or check, and whether it's known.
    QPair<int, bool> bonusFor(const QVariantMap &row, const QString &what) const;
    QString m_monstersRules;
    std::function<int(int)> m_roll;
};
