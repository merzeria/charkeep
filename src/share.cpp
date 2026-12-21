// A character as one file to give someone: the character, their pictures
// and their PDF sheet, in <Name>.charkeep. Adding one treats it as a file
// from anyone: only what a character has is taken, every part is checked
// for what it says it is and kept within bounds, and nothing already there
// is written over.

#include "backend.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>

namespace {

// As equipment.cpp's: no control characters, and a bounded length.
QString cleanName(const QString &text, int limit = 60) {
    static const QRegularExpression control("[\\x00-\\x1f\\x7f]+");
    return QString(text).replace(control, " ").simplified().left(limit);
}

constexpr qint64 kMaxSheet = 25 * 1024 * 1024;
constexpr qint64 kMaxPicture = 12 * 1024 * 1024;
constexpr qint64 kMaxFile = 80 * 1024 * 1024;
constexpr qint64 kMaxCharacter = 512 * 1024;
const QStringList kKinds{"portrait", "full", "token"};
// What a character is made of; anything else in a shared file is left out.
const QStringList kFields{"className", "xp", "milestone", "level", "sheetLevel", "rules", "hp", "stats",
                          "subclass", "feats", "spells", "build", "equipment", "extras"};

QString fileBase(const QString &name, const QString &fallback) {
    static const QRegularExpression unsafe("[^\\w \\-]+", QRegularExpression::UseUnicodePropertiesOption);
    QString base = QString(name).replace(unsafe, "").simplified().left(40);
    return base.isEmpty() ? fallback : base;
}

QString freePath(const QString &folder, const QString &base, const QString &suffix) {
    QString path = folder + "/" + base + suffix;
    for (int n = 2; QFileInfo::exists(path) && n < 1000; ++n)
        path = folder + QStringLiteral("/%1 %2%3").arg(base).arg(n).arg(suffix);
    return path;
}

bool writeWhole(const QString &path, const QByteArray &data) {
    QSaveFile out(path);
    out.setDirectWriteFallback(false);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && out.open(QIODevice::WriteOnly)
           && out.write(data) == data.size() && out.commit();
}

// The picture is the kind its name says.
bool pictureIs(const QByteArray &data, const QString &ext) {
    if (ext == "png")
        return data.startsWith("\x89PNG\r\n\x1a\n");
    if (ext == "jpg")
        return data.startsWith("\xff\xd8\xff");
    if (ext == "webp")
        return data.size() > 12 && data.startsWith("RIFF") && data.mid(8, 4) == "WEBP";
    return false;
}

QByteArray readFile(const QString &path, qint64 max) {
    QFile file(path);
    if (!QFileInfo(path).isFile() || QFileInfo(path).isSymLink() || file.size() > max || !file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

}

void Backend::shareCharacter(const QString &who) {
    const QString id = who.isEmpty() ? character().value("id").toString() : who;
    QFile store(m_storePath);
    QJsonObject c;
    if (store.open(QIODevice::ReadOnly))
        for (const QJsonValue &v : QJsonDocument::fromJson(store.readAll()).object().value("characters").toArray())
            if (v.toObject().value("id").toString() == id)
                c = v.toObject();
    if (c.isEmpty())
        return;

    QJsonObject files;
    const QString sheet = absolutePdf(c.value("pdf").toString());
    if (!sheet.isEmpty()) {
        const QByteArray pdf = readFile(sheet, kMaxSheet);
        if (pdf.startsWith("%PDF-"))
            files["sheet"] = QJsonObject{{"name", QFileInfo(sheet).fileName()}, {"data", QString::fromLatin1(pdf.toBase64())}};
    }
    QJsonObject build = c.value("build").toObject();
    QJsonObject picture = build.value("picture").toObject();
    for (const QString &kind : kKinds) {
        const QString stored = picture.value(kind).toString();
        const QString path = pictureFile(id, stored);
        const QString ext = QFileInfo(stored).suffix();
        const QByteArray data = path.isEmpty() ? QByteArray() : readFile(path, kMaxPicture);
        if (pictureIs(data, ext))
            files[kind] = QJsonObject{{"ext", ext}, {"data", QString::fromLatin1(data.toBase64())}};
        picture.remove(kind);
    }
    // Paths belong to this computer; the receiver makes their own.
    if (picture.isEmpty())
        build.remove("picture");
    else
        build["picture"] = picture;
    c["build"] = build;
    c.remove("id");
    c.remove("pdf");

    const QJsonObject doc{{"charkeep", "character"}, {"version", 1}, {"character", c}, {"files", files}};
    const QString name = c.value("name").toString();
    const QString path = freePath(dataFolder(), fileBase(name, "Character"), ".charkeep");
    if (!writeWhole(path, QJsonDocument(doc).toJson(QJsonDocument::Compact))) {
        fail("no-folder");
        return;
    }
    setNotice({{"kind", "shared"}, {"name", name}, {"path", path},
               {"sheet", files.contains("sheet")}, {"pictures", files.contains("portrait") || files.contains("full")}});
}

bool Backend::importShared(const QString &path) {
    if (m_leveling)
        return false;
    QFile file(path);
    if (!QFileInfo(path).isFile() || file.size() > kMaxFile || !file.open(QIODevice::ReadOnly)) {
        fail("unreadable");
        return false;
    }
    const QJsonObject doc = QJsonDocument::fromJson(file.readAll()).object();
    const QJsonObject in = doc.value("character").toObject();
    const QString name = cleanName(in.value("name").toString(), 40);
    if (doc.value("charkeep").toString() != "character" || doc.value("version").toInt() != 1 || name.isEmpty()) {
        fail("not-shared");
        return false;
    }

    QJsonObject c{{"name", name}, {"pdf", ""}};
    for (const QString &field : kFields)
        if (in.contains(field))
            c[field] = in.value(field);
    c["className"] = cleanName(c.value("className").toString(), 40);
    c["rules"] = c.value("rules").toString() == "2024" ? "2024" : "2014";
    // Paths from the other computer never come along: the files are placed
    // here, and the character points at them below.
    QJsonObject build = c.value("build").toObject();
    QJsonObject picture = build.value("picture").toObject();
    for (const QString &kind : kKinds)
        picture.remove(kind);
    if (!picture.isEmpty())
        build["picture"] = picture;
    else
        build.remove("picture");
    c["build"] = build;
    if (QJsonDocument(c).toJson(QJsonDocument::Compact).size() > kMaxCharacter) {
        fail("not-shared");
        return false;
    }

    const QJsonObject files = doc.value("files").toObject();
    const QByteArray pdf = QByteArray::fromBase64(files.value("sheet").toObject().value("data").toString().toLatin1());
    const QString id = insertCharacter(c);
    if (id.isEmpty())
        return false;

    QString sheet;
    if (pdf.startsWith("%PDF-") && pdf.size() <= kMaxSheet) {
        sheet = freePath(dataFolder(), fileBase(name, "Character"), ".pdf");
        if (!writeWhole(sheet, pdf))
            sheet.clear();
    }
    QJsonObject placed;
    qint64 stamp = QDateTime::currentMSecsSinceEpoch();
    for (const QString &kind : kKinds) {
        const QJsonObject f = files.value(kind).toObject();
        const QString ext = f.value("ext").toString();
        const QByteArray data = QByteArray::fromBase64(f.value("data").toString().toLatin1());
        if (data.size() > kMaxPicture || !pictureIs(data, ext))
            continue;
        const QString stored = QStringLiteral("pictures/%1-%2-%3.%4").arg(id, kind).arg(stamp++).arg(ext);
        if (writeWhole(dataFolder() + "/" + stored, data))
            placed[kind] = stored;
    }
    if (!sheet.isEmpty() || !placed.isEmpty())
        saveCharacter(id, [&](QJsonObject &o) {
            if (!sheet.isEmpty())
                o["pdf"] = portablePdf(sheet);
            QJsonObject b = o.value("build").toObject();
            QJsonObject p = b.value("picture").toObject();
            for (auto it = placed.begin(); it != placed.end(); ++it)
                p[it.key()] = it.value();
            if (!p.isEmpty())
                b["picture"] = p;
            o["build"] = b;
        });
    load();
    selectId(id);
    setNotice({{"kind", "received"}, {"name", name}, {"path", sheet}});
    return true;
}

QString Backend::sharedFile(const QString &argument) {
    if (argument.isEmpty())
        return {};
    const QUrl url(argument);
    const QString path = url.isLocalFile() ? url.toLocalFile() : argument;
    const QFileInfo info(path);
    if (info.suffix().compare("charkeep", Qt::CaseInsensitive) != 0 || !info.isFile())
        return {};
    return info.absoluteFilePath();
}

bool Backend::openArgument(const QString &argument) {
    const QString path = sharedFile(argument);
    if (path.isEmpty())
        return false;
    importShared(path);
    return true;
}
