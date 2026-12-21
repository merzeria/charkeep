#pragma once

#include <QString>
#include <QStringList>
#include <QVariantList>

// The folder the characters live in, and its backups. Kept apart from the
// Backend so it can be tested on a folder of its own.
//
// A backup is a folder in <data>/backups named for when it was made, with a
// copy of everything the app keeps (the list, the session log, the fight,
// the sheets and the pictures) and a backup.json saying what's in it. It is
// made in a hidden folder first and renamed into place, so a backup that is
// there is whole.
namespace DataFolder {

// What the app keeps in a data folder, as paths from it: characters.json,
// session-log.json, encounter.json, the PDFs beside them (not the sheet
// helper's .bak copies) and pictures/. Hidden files are left out.
QStringList contents(const QString &folder);

// Makes a backup of the folder and returns its name. With onlyIfChanged, a
// folder that is just as the newest backup has it makes none, and "" comes
// back with no error. Errors go into *error.
QString backUp(const QString &folder, const QString &reason, bool onlyIfChanged, QString *error);

// The backups, newest first: {name, when (ms since the epoch), reason,
// characters, files}.
QVariantList list(const QString &folder);

// Puts every file of the backup back where it was, each written whole, and
// only those that differ. Files made since are left as they are.
bool restore(const QString &folder, const QString &name, QString *error);

// Keeps the newest `keep` backups and removes the rest, and any half-made one.
void prune(const QString &folder, int keep);

// Where the characters go when the user chooses `chosen`: the folder itself
// if it already has a list, is empty or is called CharKeep, and otherwise an
// CharKeep folder in it.
QString target(const QString &chosen);

// Copies what the app keeps, and its backups, from one data folder into
// another, never over a file that is already there. The list goes last, so
// a copy that stops halfway leaves no list there to be opened.
bool copyAll(const QString &from, const QString &to, QString *error);

// The sample party in a new folder: the lists, and a mark saying it's the
// sample, so only that folder is ever removed.
bool makeSample(const QString &folder, QString *error);
// Removes the sample folder, unless the app is using it.
void clearSample(const QString &folder, const QString &inUse);

// The folder the user chose, from the app's settings file, or "".
QString chosen(const QString &iniPath);
void setChosen(const QString &iniPath, const QString &folder);

}
