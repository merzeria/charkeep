#include "datafolder.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QUuid>

namespace {

const QString kManifest = QStringLiteral("backup.json");
const QString kList = QStringLiteral("characters.json");

QString backupsOf(const QString &folder) { return folder + QStringLiteral("/backups"); }

// Backups are named for when they were made, without colons for Windows.
const QRegularExpression kBackupName(QStringLiteral("^\\d{4}-\\d\\d-\\d\\d \\d\\d\\.\\d\\d\\.\\d\\d( \\(\\d+\\))?$"));

QByteArray hashOf(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(&file);
    return hash.result().toHex();
}

QJsonObject hashes(const QString &folder, const QStringList &files) {
    QJsonObject out;
    for (const QString &rel : files)
        out[rel] = QString::fromLatin1(hashOf(folder + "/" + rel));
    return out;
}

QJsonObject manifestOf(const QString &dir) {
    QFile file(dir + "/" + kManifest);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

int characterCount(const QString &listPath) {
    QFile file(listPath);
    if (!file.open(QIODevice::ReadOnly))
        return 0;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    return int(doc.isArray() ? doc.array().size() : doc.object().value("characters").toArray().size());
}

// A file copied and checked: the copy must read back the same.
bool copyChecked(const QString &from, const QString &to) {
    if (!QDir().mkpath(QFileInfo(to).absolutePath()) || !QFile::copy(from, to))
        return false;
    if (hashOf(from) != hashOf(to)) {
        QFile::remove(to);
        return false;
    }
    return true;
}

// A path from inside the folder that can't climb out of it.
bool safeRelative(const QString &rel) {
    return !rel.isEmpty() && !QDir::isAbsolutePath(rel) && !rel.split('/').contains("..") && !rel.contains('\\');
}

}

namespace DataFolder {

QStringList contents(const QString &folder) {
    QStringList out;
    const QDir dir(folder);
    for (const QString &name : {kList, QStringLiteral("session-log.json"), QStringLiteral("encounter.json")})
        if (QFileInfo(dir.filePath(name)).isFile())
            out << name;
    // The sheets, and the cards made from them. The sheet helper's .bak
    // copies are its own, and left to it.
    const QFileInfoList pdfs = dir.entryInfoList({"*.pdf", "*.PDF"}, QDir::Files, QDir::Name);
    for (const QFileInfo &pdf : pdfs)
        out << pdf.fileName();
    QDirIterator pictures(dir.filePath("pictures"), QDir::Files, QDirIterator::Subdirectories);
    while (pictures.hasNext()) {
        const QFileInfo file(pictures.next());
        out << dir.relativeFilePath(file.absoluteFilePath());
    }
    std::sort(out.begin(), out.end());
    return out;
}

QString backUp(const QString &folder, const QString &reason, bool onlyIfChanged, QString *error) {
    const QStringList files = contents(folder);
    if (files.isEmpty())
        return {};
    const QJsonObject now = hashes(folder, files);
    if (onlyIfChanged) {
        const QVariantList backups = list(folder);
        if (!backups.isEmpty()) {
            const QString newest = backups.first().toMap().value("name").toString();
            if (manifestOf(backupsOf(folder) + "/" + newest).value("files").toObject() == now)
                return {};
        }
    }

    QDir backups(backupsOf(folder));
    if (!backups.mkpath(".")) {
        *error = QStringLiteral("no-folder");
        return {};
    }
    const QString partial = backups.filePath(".new-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
    const auto fail = [&](const QString &code) {
        QDir(partial).removeRecursively();
        *error = code;
        return QString();
    };
    for (const QString &rel : files)
        if (!copyChecked(folder + "/" + rel, partial + "/" + rel))
            return fail("backup-copy");
    const qint64 when = QDateTime::currentMSecsSinceEpoch();
    const QJsonObject manifest{{"version", 1},
                               {"when", double(when)},
                               {"reason", reason},
                               {"characters", characterCount(folder + "/" + kList)},
                               {"files", now}};
    QSaveFile out(partial + "/" + kManifest);
    out.setDirectWriteFallback(false);
    if (!out.open(QIODevice::WriteOnly) || out.write(QJsonDocument(manifest).toJson()) < 0 || !out.commit())
        return fail("backup-copy");

    const QString stamp = QDateTime::fromMSecsSinceEpoch(when).toString("yyyy-MM-dd HH.mm.ss");
    QString name = stamp;
    for (int n = 2; QFileInfo::exists(backups.filePath(name)); ++n)
        name = QStringLiteral("%1 (%2)").arg(stamp).arg(n);
    if (!QDir().rename(partial, backups.filePath(name)))
        return fail("backup-copy");
    return name;
}

QVariantList list(const QString &folder) {
    QVariantList out;
    const QDir backups(backupsOf(folder));
    for (const QString &name : backups.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!kBackupName.match(name).hasMatch())
            continue;
        const QJsonObject m = manifestOf(backups.filePath(name));
        if (m.isEmpty())
            continue;
        out << QVariantMap{{"name", name},
                           {"when", m.value("when").toDouble()},
                           {"reason", m.value("reason").toString()},
                           {"characters", m.value("characters").toInt()},
                           {"files", int(m.value("files").toObject().size())}};
    }
    std::sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        if (x.value("when").toDouble() != y.value("when").toDouble())
            return x.value("when").toDouble() > y.value("when").toDouble();
        return x.value("name").toString() > y.value("name").toString();
    });
    return out;
}

bool restore(const QString &folder, const QString &name, QString *error) {
    if (!kBackupName.match(name).hasMatch()) {
        *error = QStringLiteral("no-backup");
        return false;
    }
    const QString dir = backupsOf(folder) + "/" + name;
    const QJsonObject files = manifestOf(dir).value("files").toObject();
    if (files.isEmpty()) {
        *error = QStringLiteral("no-backup");
        return false;
    }
    // Every file is checked before any is written, so a damaged backup
    // changes nothing.
    for (auto it = files.begin(); it != files.end(); ++it)
        if (!safeRelative(it.key()) || QString::fromLatin1(hashOf(dir + "/" + it.key())) != it.value().toString()) {
            *error = QStringLiteral("backup-damaged");
            return false;
        }
    // The list last: the bar plugin and the app see it change once
    // everything it names is back.
    QStringList order = files.keys();
    order.removeOne(kList);
    if (files.contains(kList))
        order << kList;
    for (const QString &rel : order) {
        const QString to = folder + "/" + rel;
        if (QString::fromLatin1(hashOf(to)) == files.value(rel).toString())
            continue;
        QFile in(dir + "/" + rel);
        QSaveFile out(to);
        out.setDirectWriteFallback(false);
        if (!QDir().mkpath(QFileInfo(to).absolutePath()) || !in.open(QIODevice::ReadOnly)
            || !out.open(QIODevice::WriteOnly) || out.write(in.readAll()) < 0 || !out.commit()) {
            *error = QStringLiteral("restore-write");
            return false;
        }
    }
    return true;
}

void prune(const QString &folder, int keep) {
    const QVariantList backups = list(folder);
    const QDir dir(backupsOf(folder));
    for (qsizetype i = keep; i < backups.size(); ++i)
        QDir(dir.filePath(backups[i].toMap().value("name").toString())).removeRecursively();
    for (const QString &partial : dir.entryList({".new-*"}, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot))
        QDir(dir.filePath(partial)).removeRecursively();
}

QString target(const QString &chosen) {
    const QDir dir(chosen);
    if (QFileInfo(dir.filePath(kList)).isFile() || dir.dirName().compare("Omasheet", Qt::CaseInsensitive) == 0
        || dir.isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot))
        return QDir::cleanPath(dir.absolutePath());
    return QDir::cleanPath(dir.absoluteFilePath("Omasheet"));
}

bool copyAll(const QString &from, const QString &to, QString *error) {
    QStringList files = contents(from);
    QDirIterator backups(backupsOf(from), QDir::Files, QDirIterator::Subdirectories);
    const QDir source(from);
    while (backups.hasNext()) {
        const QString rel = source.relativeFilePath(backups.next());
        if (!rel.contains("/.new-"))
            files << rel;
    }
    files.removeOne(kList);
    if (!QDir().mkpath(to)) {
        *error = QStringLiteral("no-folder");
        return false;
    }
    for (const QString &rel : files) {
        if (QFileInfo::exists(to + "/" + rel))
            continue;
        if (!copyChecked(from + "/" + rel, to + "/" + rel)) {
            *error = QStringLiteral("move-copy");
            return false;
        }
    }
    // The list goes in under another name and is renamed into place, which
    // never replaces one that is there.
    if (QFileInfo(from + "/" + kList).isFile() && !QFileInfo::exists(to + "/" + kList)) {
        const QString part = to + "/.characters.json.part";
        QFile::remove(part);
        if (!copyChecked(from + "/" + kList, part) || !QFile::rename(part, to + "/" + kList)) {
            QFile::remove(part);
            *error = QStringLiteral("move-copy");
            return false;
        }
    }
    return true;
}

bool makeSample(const QString &folder, QString *error) {
    clearSample(folder, {});
    if (!QDir().mkpath(folder)) {
        *error = QStringLiteral("no-folder");
        return false;
    }
    // Written out rather than copied: a copy of a compiled-in file is read-only.
    for (const QString &name : {QStringLiteral(".omasheet-sample"), QStringLiteral("session-log.json"),
                                QStringLiteral("encounter.json"), kList}) {
        QByteArray bytes;
        if (name != ".omasheet-sample") {
            QFile in(":/sample/" + name);
            if (!in.open(QIODevice::ReadOnly)) {
                *error = QStringLiteral("no-sample");
                return false;
            }
            bytes = in.readAll();
        }
        QSaveFile out(folder + "/" + name);
        out.setDirectWriteFallback(false);
        if (!out.open(QIODevice::WriteOnly) || out.write(bytes) < 0 || !out.commit()) {
            *error = QStringLiteral("no-folder");
            return false;
        }
    }
    return true;
}

void clearSample(const QString &folder, const QString &inUse) {
    if (folder.isEmpty() || QDir::cleanPath(folder) == QDir::cleanPath(inUse)
        || !QFileInfo(folder + "/.omasheet-sample").isFile())
        return;
    QDir(folder).removeRecursively();
}

QString chosen(const QString &iniPath) {
    return QSettings(iniPath, QSettings::IniFormat).value("data/folder").toString();
}

void setChosen(const QString &iniPath, const QString &folder) {
    QSettings settings(iniPath, QSettings::IniFormat);
    if (folder.isEmpty())
        settings.remove("data/folder");
    else
        settings.setValue("data/folder", folder);
    settings.sync();
}

}
