// Pictures of a character: a portrait, a full picture, and a token, the
// portrait's round crop saved small, its corners transparent, for lists and
// the bar plugin, which then needn't crop or mask anything (a shader mask
// draws nothing where Qt renders without a GPU). Each is a copy of its own in the pictures folder
// beside the list (the user's file stays where it was), kept in build.picture
// by its path from the list's folder, so the folder can move:
//   build.picture  {"portrait": "pictures/gunnar-portrait-1765880000000.jpg",
//                   "full": "pictures/gunnar-full-1765880000000.jpg",
//                   "token": "pictures/gunnar-token-1765880000000.png",
//                   "crop": {"x": 0.5, "y": 0.4, "size": 0.8}}
// crop is the token's square on the portrait: its centre, as a fraction of
// the picture's width and height, and its side, as a fraction of the
// shorter side. A new copy gets a new name, so nothing showing the old one
// keeps a stale image; the old copy is then removed. Only files named this
// way, for this character, in that folder are ever removed.

#include "backend.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonObject>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>
#include <algorithm>

namespace {

constexpr qint64 kMaxPictureBytes = 40 * 1024 * 1024;
constexpr int kMaxPictureSide = 12000;
constexpr int kTokenSide = 320;

QJsonObject defaultCrop(bool fromFull) {
    // A portrait is mostly head; a full picture's head is near its top.
    return fromFull ? QJsonObject{{"x", 0.5}, {"y", 0.2}, {"size", 0.42}}
                    : QJsonObject{{"x", 0.5}, {"y", 0.4}, {"size", 0.8}};
}

QJsonObject clampedCrop(double x, double y, double size) {
    return QJsonObject{{"x", std::clamp(x, 0.0, 1.0)}, {"y", std::clamp(y, 0.0, 1.0)}, {"size", std::clamp(size, 0.1, 1.0)}};
}

} // namespace

QString Backend::picturesFolder() const { return QFileInfo(m_storePath).absolutePath() + "/pictures"; }

// The file a stored picture path names, when it's one of this character's
// copies; otherwise empty, so a path edited by hand can't point anywhere else.
QString Backend::pictureFile(const QString &id, const QString &stored) const {
    static const QRegularExpression ours("^pictures/([a-z0-9-]{1,40})-(portrait|full|token)-\\d{1,16}\\.(jpg|png|webp)$");
    const auto m = ours.match(stored);
    if (!m.hasMatch() || m.captured(1) != id)
        return {};
    return QFileInfo(m_storePath).absolutePath() + "/" + stored;
}

void Backend::removePictureFile(const QString &id, const QString &stored) {
    const QString path = pictureFile(id, stored);
    if (!path.isEmpty() && QFileInfo(path).isFile() && !QFileInfo(path).isSymLink())
        QFile::remove(path);
}

// What a character's list entry shows: file URLs for the pictures it has.
QVariantMap Backend::picturesOf(const QVariantMap &c) const {
    const QString id = c.value("id").toString();
    const QVariantMap stored = c.value("build").toMap().value("picture").toMap();
    QVariantMap out;
    for (const QString kind : {"portrait", "full", "token"}) {
        const QString path = pictureFile(id, stored.value(kind).toString());
        if (!path.isEmpty() && QFileInfo::exists(path))
            out[kind] = QUrl::fromLocalFile(path).toString();
    }
    const QVariantMap crop = stored.value("crop").toMap();
    out["crop"] = crop.isEmpty() ? defaultCrop(!out.contains("portrait")).toVariantMap() : crop;
    return out;
}

void Backend::choosePicture(const QString &kind) {
    if (!m_picker || m_leveling || (kind != "portrait" && kind != "full") || character().isEmpty())
        return;
    m_pickFor = kind;
    m_picker->openImage();
}

// A picture for the current character, from a file chosen or dropped.
bool Backend::setPicture(const QString &kind, const QUrl &url) {
    const QString id = character().value("id").toString();
    if ((kind != "portrait" && kind != "full") || id.isEmpty() || m_leveling)
        return false;
    const QString source = url.isLocalFile() ? url.toLocalFile() : url.toString();
    QFile in(source);
    if (!QFileInfo(source).isFile() || QFileInfo(source).size() > kMaxPictureBytes || !in.open(QIODevice::ReadOnly)) {
        fail("picture");
        return false;
    }
    const QByteArray data = in.readAll();
    in.close();
    // Checked by what's in it, not by its name.
    QBuffer buffer;
    buffer.setData(data);
    QImageReader reader(&buffer);
    const QByteArray format = reader.format();
    const QSize size = reader.size();
    static const QHash<QByteArray, QString> extensions{{"jpeg", "jpg"}, {"jpg", "jpg"}, {"png", "png"}, {"webp", "webp"}};
    if (!extensions.contains(format) || size.width() < 16 || size.height() < 16
        || size.width() > kMaxPictureSide || size.height() > kMaxPictureSide) {
        fail("picture");
        return false;
    }
    const QString stored = QStringLiteral("pictures/%1-%2-%3.%4")
                               .arg(id, kind)
                               .arg(QDateTime::currentMSecsSinceEpoch())
                               .arg(extensions.value(format));
    const QString target = QFileInfo(m_storePath).absolutePath() + "/" + stored;
    QSaveFile out(target);
    out.setDirectWriteFallback(false);
    if (!QDir().mkpath(picturesFolder()) || !out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
        fail("picture");
        return false;
    }
    QStringList replaced, kept{stored};
    const bool saved = saveCharacter(id, [&](QJsonObject &o) {
        QJsonObject build = o.value("build").toObject();
        QJsonObject picture = build.value("picture").toObject();
        replaced << picture.value(kind).toString();
        picture[kind] = stored;
        // A new portrait is cropped afresh; a full picture gives the token
        // only while there's no portrait.
        if (kind == "portrait" || picture.value("portrait").toString().isEmpty()) {
            const QJsonObject crop = defaultCrop(kind == "full");
            picture["crop"] = crop;
            replaced << picture.value("token").toString();
            const QString token = makeToken(id, target, crop);
            kept << token;
            if (token.isEmpty())
                picture.remove("token");
            else
                picture["token"] = token;
        }
        build["picture"] = picture;
        o["build"] = build;
    });
    if (!saved) {
        QFile::remove(target);
        return false;
    }
    for (const QString &old : std::as_const(replaced))
        if (!kept.contains(old))
            removePictureFile(id, old);
    load();
    return true;
}

void Backend::setPortraitCrop(double x, double y, double size) {
    const QString id = character().value("id").toString();
    if (id.isEmpty() || m_leveling)
        return;
    QString replaced, made;
    const bool saved = saveCharacter(id, [&](QJsonObject &o) {
        QJsonObject build = o.value("build").toObject();
        QJsonObject picture = build.value("picture").toObject();
        const QString from = picture.value("portrait").toString().isEmpty() ? picture.value("full").toString()
                                                                           : picture.value("portrait").toString();
        const QString file = pictureFile(id, from);
        if (file.isEmpty())
            return;
        const QJsonObject crop = clampedCrop(x, y, size);
        made = makeToken(id, file, crop);
        if (made.isEmpty())
            return;
        replaced = picture.value("token").toString();
        picture["crop"] = crop;
        picture["token"] = made;
        build["picture"] = picture;
        o["build"] = build;
    });
    if (saved && !made.isEmpty()) {
        if (replaced != made)
            removePictureFile(id, replaced);
        load();
    } else if (!made.isEmpty()) {
        removePictureFile(id, made);
    }
}

void Backend::removePicture(const QString &kind) {
    const QString id = character().value("id").toString();
    if ((kind != "portrait" && kind != "full") || id.isEmpty() || m_leveling)
        return;
    QStringList replaced, kept;
    const bool saved = saveCharacter(id, [&](QJsonObject &o) {
        QJsonObject build = o.value("build").toObject();
        QJsonObject picture = build.value("picture").toObject();
        replaced << picture.value(kind).toString();
        picture.remove(kind);
        // The token follows what's left: the full picture, or nothing.
        const bool tokenFromThis = kind == "portrait" || picture.value("portrait").toString().isEmpty();
        if (tokenFromThis) {
            replaced << picture.value("token").toString();
            picture.remove("token");
            picture.remove("crop");
            const QString full = pictureFile(id, picture.value("full").toString());
            if (kind == "portrait" && !full.isEmpty()) {
                const QJsonObject crop = defaultCrop(true);
                const QString token = makeToken(id, full, crop);
                kept << token;
                if (!token.isEmpty()) {
                    picture["token"] = token;
                    picture["crop"] = crop;
                }
            }
        }
        if (picture.isEmpty())
            build.remove("picture");
        else
            build["picture"] = picture;
        o["build"] = build;
    });
    if (!saved)
        return;
    for (const QString &old : std::as_const(replaced))
        if (!kept.contains(old))
            removePictureFile(id, old);
    load();
}

// The round crop as a small PNG, transparent outside the circle; returns
// its stored path, or empty.
QString Backend::makeToken(const QString &id, const QString &file, const QJsonObject &crop) {
    QImageReader reader(file);
    reader.setAutoTransform(true);
    QSize size = reader.size();
    if (!size.isValid() || size.width() > kMaxPictureSide || size.height() > kMaxPictureSide)
        return {};
    // Decoding at most 2048 pixels across is plenty for a 320-pixel token.
    if (std::max(size.width(), size.height()) > 2048) {
        size.scale(2048, 2048, Qt::KeepAspectRatio);
        reader.setScaledSize(size);
    }
    const QImage image = reader.read();
    if (image.isNull())
        return {};
    const int w = image.width(), h = image.height();
    const int side = std::max(1, int(std::clamp(crop.value("size").toDouble(0.8), 0.1, 1.0) * std::min(w, h)));
    const int cx = int(std::clamp(crop.value("x").toDouble(0.5), 0.0, 1.0) * w);
    const int cy = int(std::clamp(crop.value("y").toDouble(0.4), 0.0, 1.0) * h);
    const QRect square(std::clamp(cx - side / 2, 0, w - side), std::clamp(cy - side / 2, 0, h - side), side, side);
    const QImage square_ = image.copy(square).scaled(kTokenSide, kTokenSide, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QImage token(kTokenSide, kTokenSide, QImage::Format_ARGB32_Premultiplied);
    token.fill(Qt::transparent);
    {
        QPainter painter(&token);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        QPainterPath circle;
        circle.addEllipse(QRectF(0, 0, kTokenSide, kTokenSide));
        painter.setClipPath(circle);
        painter.drawImage(0, 0, square_);
    }
    const QString stored = QStringLiteral("pictures/%1-token-%2.png").arg(id).arg(QDateTime::currentMSecsSinceEpoch());
    QSaveFile out(QFileInfo(m_storePath).absolutePath() + "/" + stored);
    out.setDirectWriteFallback(false);
    if (!QDir().mkpath(picturesFolder()) || !out.open(QIODevice::WriteOnly) || !token.save(&out, "PNG") || !out.commit())
        return {};
    return stored;
}
