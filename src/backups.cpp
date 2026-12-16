// Backups of the data folder, and moving it (datafolder.cpp does the files).

#include "backend.h"
#include "datafolder.h"
#include "encounter.h"
#include "sessionlog.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

namespace {
QString standardFolder() {
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/Omasheet";
}
}

QString Backend::dataFolder() const { return QFileInfo(m_storePath).absolutePath(); }

bool Backend::dataFolderIsDefault() const {
    return QDir::cleanPath(dataFolder()) == QDir::cleanPath(standardFolder());
}

void Backend::setDataNote(const QVariantMap &note) {
    m_dataNote = note;
    emit dataNoteChanged();
}

void Backend::dismissDataNote() {
    if (!m_dataNote.isEmpty())
        setDataNote({});
}

void Backend::refreshBackups() {
    m_backups = DataFolder::list(dataFolder());
    emit backupsChanged();
}

void Backend::startAutoBackups() {
    refreshBackups();
    // Once the window is up, and then every two hours while the app is open.
    m_autoBackup.setInterval(2 * 60 * 60 * 1000);
    connect(&m_autoBackup, &QTimer::timeout, this, [this] { backUpIfChanged("auto"); });
    m_autoBackup.start();
    QTimer::singleShot(3000, this, [this] { backUpIfChanged("start"); });
}

QString Backend::backUpIfChanged(const QString &reason) {
    QString error;
    const QString name = DataFolder::backUp(dataFolder(), reason, true, &error);
    if (!error.isEmpty())
        setDataNote({{"kind", "failed"}, {"code", error}});
    if (!name.isEmpty()) {
        DataFolder::prune(dataFolder(), kBackupsKept);
        refreshBackups();
    }
    return name;
}

void Backend::backUpNow() {
    QString error;
    const QString name = DataFolder::backUp(dataFolder(), "manual", true, &error);
    if (!error.isEmpty()) {
        setDataNote({{"kind", "failed"}, {"code", error}});
        return;
    }
    if (name.isEmpty() && m_backups.isEmpty()) {
        setDataNote({{"kind", "nothing"}});
        return;
    }
    if (!name.isEmpty())
        DataFolder::prune(dataFolder(), kBackupsKept);
    refreshBackups();
    // Unchanged since the newest backup: that one already has it all.
    setDataNote({{"kind", name.isEmpty() ? "unchanged" : "backedUp"}, {"when", m_backups.value(0).toMap().value("when")}});
}

void Backend::restoreBackup(const QString &name) {
    QString error;
    // What's there now is kept first, so the restore can be undone.
    DataFolder::backUp(dataFolder(), "beforeRestore", true, &error);
    if (!error.isEmpty() || !DataFolder::restore(dataFolder(), name, &error)) {
        setDataNote({{"kind", "failed"}, {"code", error}});
        refreshBackups();
        return;
    }
    DataFolder::prune(dataFolder(), kBackupsKept + 1);
    // The log and the fight first: the list loading tells the log what
    // changed, and it must compare with the log as it was then, or the
    // restored hit points read as healing.
    m_log->reload();
    m_encounter->reload();
    load();
    refreshBackups();
    QVariantMap restored;
    for (const QVariant &b : std::as_const(m_backups))
        if (b.toMap().value("name") == name)
            restored = b.toMap();
    setDataNote({{"kind", "restored"}, {"when", restored.value("when")}});
}

bool Backend::sample() const {
    return QDir::cleanPath(dataFolder()) == QDir::cleanPath(m_sampleFolder);
}

void Backend::startSample() {
    if (m_storeFixed || sample())
        return;
    QString error;
    if (!DataFolder::makeSample(m_sampleFolder, &error)) {
        setDataNote({{"kind", "failed"}, {"code", error}});
        return;
    }
    QSettings(m_settingsPath, QSettings::IniFormat).setValue("data/sample", true);
    emit restartWanted();
}

void Backend::leaveSample() {
    if (!sample())
        return;
    QSettings(m_settingsPath, QSettings::IniFormat).remove("data/sample");
    emit restartWanted();
}

void Backend::openDataFolder() {
    QDesktopServices::openUrl(QUrl::fromLocalFile(dataFolder()));
}

void Backend::chooseDataFolder() {
    if (m_storeFixed || !m_picker || sample())
        return;
    m_pickFor = "folder";
    m_picker->openFolder();
}

void Backend::dataFolderChosen(const QString &path) {
    const QString target = DataFolder::target(path);
    const QString current = QDir::cleanPath(dataFolder());
    if (target == current) {
        setDataNote({{"kind", "same"}});
        return;
    }
    // The backups go along, so a folder inside this one would copy into itself.
    if (target.startsWith(current + "/")) {
        setDataNote({{"kind", "inside"}});
        return;
    }
    const QString list = target + "/characters.json";
    QVariantMap pending{{"path", target}, {"mode", QFileInfo(list).isFile() ? "use" : "copy"}};
    if (QFileInfo(list).isFile()) {
        QFile file(list);
        int count = 0;
        if (file.open(QIODevice::ReadOnly)) {
            const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
            count = int(doc.isArray() ? doc.array().size() : doc.object().value("characters").toArray().size());
        }
        pending["characters"] = count;
    }
    m_dataNote.clear();
    m_pendingFolder = pending;
    emit dataNoteChanged();
}

void Backend::cancelDataFolder() {
    m_pendingFolder.clear();
    emit dataNoteChanged();
}

void Backend::confirmDataFolder() {
    const QVariantMap pending = std::exchange(m_pendingFolder, {});
    const QString target = pending.value("path").toString();
    if (target.isEmpty() || m_storeFixed)
        return;
    QString error;
    if (pending.value("mode") == "copy") {
        // A backup to take along, of everything as it is now.
        backUpIfChanged("move");
        if (!DataFolder::copyAll(dataFolder(), target, &error)) {
            setDataNote({{"kind", "failed"}, {"code", error}});
            return;
        }
    }
    // The standard folder needs no setting: it's where the app looks anyway.
    const bool standard = QDir::cleanPath(target) == QDir::cleanPath(standardFolder());
    // m_settingsPath is the file defaultStorePath() reads when the app
    // starts on its own folder.
    DataFolder::setChosen(m_settingsPath, standard ? QString() : target);
    setDataNote({{"kind", "moving"}, {"path", target}});
    emit restartWanted();
}
