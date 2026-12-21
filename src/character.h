#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

// The rules that turn what a character is and carries into the numbers on
// a sheet: ability modifiers, saves, skills, Armor Class, attacks, carried
// weight. They read the SRD data compiled into the app (rules.json), and
// what Character Keeper keeps about the character in the shared list:
//
//   build      what a character is: species, background, ability scores,
//              proficiencies, fighting styles (made by the builder, or only
//              the parts set by hand for a character read from a sheet)
//   equipment  weapons, armor and shield, gear, coins, magic items
//   stats      what the bar plugin last read from the character's sheet
//
// derive() returns the object sheet.py writes ("values"), and the window
// shows the same numbers.
namespace Character {

const QJsonObject &rules();

QString slug(const QString &className);
QJsonObject classData(const QString &className);
// A class's name as shown ("Blood Hunter" for "blood"), from its key.
QString classTitle(const QString &key);
// Whether a class is played under these rules: Blood Hunter and the Mystic
// come from the 2014 wiki only.
bool classInRules(const QString &key, const QString &rulesName);
QString rulesOf(const QJsonObject &c);
int levelOf(const QJsonObject &c);
int profBonus(int level);
int modifier(int score);

// The weapon, armor or magic item with this name in the character's rules,
// or an empty object.
QJsonObject weapon(const QString &name, const QString &rules);
QJsonObject armor(const QString &name);
QJsonObject magicItem(const QString &name);
QJsonObject gear(const QString &name);

// Whether the character is proficient with this weapon by class, species,
// or what was added by hand.
bool proficientWith(const QJsonObject &c, const QJsonObject &weapon);

// Everything the sheet shows that follows from the character's data.
// The weapons the character has mastered (2024 rules), as weapon and mastery:
// chosen in the app first, then as the sheet names them.
QList<QPair<QString, QString>> masteriesOf(const QJsonObject &c);
// How many weapons a class at a level masters under the 2024 rules (a
// Fighter 3, then 4 at level 4); 0 for a class without Weapon Mastery.
int masteryCount(const QString &className, int level);
QJsonObject derive(const QJsonObject &c);
// What derive() works out, in the shape the bar plugin reads off a sheet
// (its "stats"), so the panel rolls with the app's numbers: the attacks
// with what's carried, saves and skills with feats and items.
QJsonObject forPlugin(const QJsonObject &derived);

// Class resources at the character's level, each with its uses and what
// brings them back ("short", "shortOne": one on a short rest, or "long").
QJsonArray resources(const QJsonObject &c, const QHash<QString, int> &mod);
// The rule for a resource by name (Grit, Rage), or an empty object.
QJsonObject knownResource(const QString &name, const QString &rules);
int resourceMax(const QJsonObject &resource, int level, const QHash<QString, int> &mod);
int hitDiceUsed(const QJsonObject &c);

// Spell slots at the character's level: {slots: [{level, max, used, left}],
// pact: {level, max, used, left} for a warlock or null, prepares: whether
// the class prepares its spells each day from a longer list}.
QJsonObject spellSlots(const QJsonObject &c);
bool preparesSpells(const QJsonObject &c);

// Hit points every level adds beyond the die and Constitution: Dwarven
// Toughness, Tough. And what one feat adds a level, for when it's taken.
int hpPerLevel(const QJsonObject &c);
// A magic item's effect as read from a page, kept to what's sane.
QJsonObject checkedEffect(const QJsonObject &effect);
int hpPerLevelOfFeat(const QString &feat, const QString &rules);

// The class's starting kit as equipment, with the kit's gold.
QJsonObject kit(const QString &className, const QString &rules);
// Weapons, armor and gear from a list of names, such as a background's.
QJsonObject kitOf(const QJsonArray &names, const QString &rules);

// Fighting styles: the names the character's class chooses from in its
// rules, how many it has at its level, the ones it has (chosen, or read
// from its sheet), what one does, and those a sheet's features name.
QJsonArray styleOptions(const QJsonObject &c);
int styleCount(const QJsonObject &c);
QStringList stylesOf(const QJsonObject &c);
QString knownStyle(const QString &name);
QString styleText(const QString &name, const QString &rules);
QStringList stylesOnSheet(const QJsonArray &sections);
// The subclass a sheet's features name for each class, by class key.
QHash<QString, QString> subclassesOnSheet(const QJsonArray &sections);

// Several classes: the list in build.classes, each {name, level, subclass},
// first the character's own; a single class is a list of one. asClass() is
// the character as though it had only that class, at that class's level,
// for the rules written for one class (resources, slots, styles).
QJsonArray classesOf(const QJsonObject &c);
bool multiclassed(const QJsonObject &c);
QJsonObject asClass(const QJsonObject &c, const QJsonObject &entry);
// "Fighter 3 / Wizard 2", or the class's name alone.
QString classText(const QJsonObject &c);
// Armor or weapon training ("armor", "weapons") from every class: all of
// the first's, and what multiclassing into each later one brings.
QJsonArray classProficiencies(const QJsonObject &c, const QString &kind);
// The abilities short of 13 that multiclassing into this class needs.
QStringList missingForClass(const QString &className, const QHash<QString, int> &scores);

// "+3" or "-1".
QString signedText(int n);

}
