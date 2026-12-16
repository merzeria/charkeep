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
#include "character.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QClipboard>
#include <QGuiApplication>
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
    out["notes"] = stored.value("notes").toString();
    out["style"] = stored.value("style").toString();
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

// ---------------------------------------------------------------- prompts
//
// A prompt to paste into any image generator, from what the app knows: the
// character's species, class and subclass, how the sheet describes them,
// what they wear and carry, and notes of the user's own (a lost arm, new
// armour), with a style line. In English, which image generators follow best.

namespace {

// Species whose look an image generator may not know by name.
QString speciesHint(const QString &species) {
    static const QHash<QString, QString> hints{
        {"giff", "a hippopotamus-headed humanoid"},
        {"aarakocra", "a bird-like humanoid with feathers and wings"},
        {"owlin", "an owl-like humanoid with feathers and wings"},
        {"kenku", "a crow-like humanoid with black feathers"},
        {"tabaxi", "a cat-like humanoid with fur and a tail"},
        {"harengon", "a rabbit-like humanoid with long ears"},
        {"tortle", "a turtle-like humanoid with a shell"},
        {"loxodon", "an elephant-headed humanoid with a trunk"},
        {"minotaur", "a bull-headed humanoid with horns"},
        {"centaur", "a centaur, human above the waist and horse below"},
        {"satyr", "a satyr, with goat legs and small horns"},
        {"firbolg", "a tall, gentle giant-kin with a cow-like nose"},
        {"goliath", "a towering, grey-skinned giant-kin with dark markings"},
        {"dragonborn", "a dragon-like humanoid with scales and a snout, no wings or tail"},
        {"kobold", "a small dragon-like humanoid with scales"},
        {"lizardfolk", "a reptilian humanoid with scales and a tail"},
        {"tiefling", "a humanoid with horns and a tail"},
        {"aasimar", "a humanoid with a faint celestial glow"},
        {"warforged", "a living construct of wood and metal plates"},
        {"autognome", "a small mechanical gnome-like construct"},
        {"triton", "a sea-dwelling humanoid with blue-green skin"},
        {"yuan", "a snake-like humanoid with scaled features"},
        {"changeling", "a pale humanoid with colourless eyes"},
        {"plasmoid", "an amorphous humanoid of translucent ooze"},
        {"thri", "an insect-like humanoid with a hard carapace"},
        {"hadozee", "an ape-like humanoid with gliding membranes"},
        {"bugbear", "a hulking, hairy goblinoid with long arms"},
        {"goblin", "a small goblin with large ears"},
        {"hobgoblin", "a tall, disciplined goblinoid"},
        {"orc", "an orc with tusks"},
        {"genasi", "a humanoid touched by an elemental plane"},
    };
    static const QRegularExpression word("[a-z]+");
    auto it = word.globalMatch(species.toLower());
    while (it.hasNext()) {
        const QString w = it.next().captured(0);
        if (hints.contains(w))
            return hints.value(w);
    }
    return {};
}

QString article(const QString &next) {
    static const QRegularExpression vowel("^[aeiouAEIOU]");
    return vowel.match(next).hasMatch() ? QStringLiteral("an") : QStringLiteral("a");
}

} // namespace

QString Backend::picturePrompt(const QVariantMap &c, const QVariantMap &appearance, bool full) {
    const QJsonObject o = QJsonObject::fromVariantMap(c);
    const QVariantMap picture = c.value("build").toMap().value("picture").toMap();
    QStringList parts;

    // Who: "Gunnar, a male Giff (a hippopotamus-headed humanoid) fighter (Gunslinger), aged 44."
    QString species = c.value("build").toMap().value("species").toString().trimmed();
    if (species.isEmpty())
        species = appearance.value("species").toString().trimmed();
    QStringList classes;
    for (const QJsonValue &v : Character::classesOf(o)) {
        const QString name = v.toObject().value("name").toString().trimmed().toLower();
        const QString sub = v.toObject().value("subclass").toObject().value("name").toString().trimmed();
        if (!name.isEmpty())
            classes << (sub.isEmpty() ? name : QStringLiteral("%1 (%2)").arg(name, sub));
    }
    QString who = appearance.value("gender").toString().trimmed().toLower();
    if (!species.isEmpty()) {
        const QString hint = speciesHint(species);
        who = (who + " " + species + (hint.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(hint))).trimmed();
    }
    who = (who + " " + classes.join(" and ")).trimmed();
    if (who.isEmpty())
        who = QStringLiteral("fantasy adventurer");
    QString subject = QStringLiteral("%1, %2 %3").arg(c.value("name").toString().trimmed(), article(who), who);
    const QString age = appearance.value("age").toString().trimmed();
    if (!age.isEmpty())
        subject += QStringLiteral(", aged %1").arg(age);
    parts << subject + ".";

    // How the sheet describes them.
    QStringList looks;
    static const QRegularExpression number("^\\d+$");
    for (const char *key : {"height", "weight", "skin", "eyes", "hair"}) {
        QString value = appearance.value(key).toString().trimmed();
        if (value.isEmpty())
            continue;
        if (QString(key) == "weight" && number.match(value).hasMatch())
            value += " lb";
        looks << QStringLiteral("%1: %2").arg(key, value);
    }
    if (!looks.isEmpty())
        parts << QStringLiteral("Looks: %1.").arg(looks.join("; "));
    const QString text = appearance.value("text").toString().trimmed();
    if (!text.isEmpty())
        parts << text;

    // What they wear and carry, as the app has it now.
    const QVariantMap equipment = c.value("equipment").toMap();
    QStringList wearing, weapons;
    const QString armor = equipment.value("armor").toMap().value("name").toString().trimmed();
    if (!armor.isEmpty())
        wearing << armor.toLower();
    if (equipment.contains("shield") && !equipment.value("shield").isNull())
        wearing << QStringLiteral("a shield");
    for (const QVariant &w : equipment.value("weapons").toList()) {
        const QString name = w.toMap().value("name").toString().trimmed().toLower();
        if (!name.isEmpty() && !weapons.contains(name) && weapons.size() < 4)
            weapons << name;
    }
    if (!wearing.isEmpty())
        parts << QStringLiteral("Wearing %1.").arg(wearing.join(" and "));
    if (!weapons.isEmpty())
        parts << QStringLiteral("Armed with %1.").arg(weapons.join(", "));

    const QString notes = picture.value("notes").toString().simplified();
    if (!notes.isEmpty())
        parts << notes + (notes.endsWith('.') ? "" : ".");
    parts << (full ? QStringLiteral("Full-body picture from head to toe, standing in a setting that suits them.")
                   : QStringLiteral("Head-and-shoulders portrait, facing the viewer."));
    const QString style = picture.value("style").toString().simplified();
    parts << (style.isEmpty() ? defaultPictureStyle() : style) + (style.endsWith('.') ? "" : ".");
    return parts.join(" ");
}

QString Backend::defaultPictureStyle() { return QStringLiteral("Detailed fantasy painting in a storybook style, soft natural light"); }

QVariantMap Backend::picturePrompts() const {
    const QVariantMap c = character();
    if (c.isEmpty())
        return {};
    const QVariantMap seen = m_appearanceId == c.value("id").toString() ? m_appearance : QVariantMap();
    return {{"portrait", picturePrompt(c, seen, false)}, {"full", picturePrompt(c, seen, true)}};
}

void Backend::loadAppearance() {
    const QString pdf = character().value("pdf").toString();
    const QString id = character().value("id").toString();
    if (pdf.isEmpty() || !QFileInfo::exists(pdf) || m_loading.contains("appearance")) {
        if (m_appearanceId != id) {
            m_appearanceId = id;
            m_appearance.clear();
            emit picturePromptsChanged();
        }
        return;
    }
    run(
        "appearance", {"appearance", pdf},
        [this, id](const QJsonObject &reply) {
            m_appearanceId = id;
            m_appearance = reply.value("appearance").toObject().toVariantMap();
            emit picturePromptsChanged();
        },
        true, true);
}

void Backend::setPictureNotes(const QString &notes, const QString &style) {
    const QString id = character().value("id").toString();
    if (id.isEmpty() || m_leveling)
        return;
    static const QRegularExpression control("[\\x00-\\x09\\x0b-\\x1f\\x7f]+");
    const QString n = QString(notes).replace(control, " ").left(1000).trimmed();
    const QString s = QString(style).replace(control, " ").simplified().left(200);
    bool changed = false;
    const bool saved = saveCharacter(id, [&](QJsonObject &o) {
        QJsonObject build = o.value("build").toObject();
        QJsonObject picture = build.value("picture").toObject();
        if (picture.value("notes").toString() == n && picture.value("style").toString() == s)
            return;
        if (n.isEmpty())
            picture.remove("notes");
        else
            picture["notes"] = n;
        if (s.isEmpty())
            picture.remove("style");
        else
            picture["style"] = s;
        if (picture.isEmpty())
            build.remove("picture");
        else
            build["picture"] = picture;
        o["build"] = build;
        changed = true;
    });
    if (saved && changed)
        load();
}

void Backend::copyText(const QString &text) {
    if (auto *clipboard = QGuiApplication::clipboard())
        clipboard->setText(text);
}
