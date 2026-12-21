// A character card: one printable page to show the table who the character
// is, with their picture, name, species and class, and the numbers people
// ask about (Armor Class, hit points, initiative, the abilities, attacks)
// and how they look. Drawn by the app itself as a PDF, black on white to
// print well, in Documents/CharKeep beside the sheets, never over a file.

#include "backend.h"
#include "character.h"

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QLocale>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QUrl>

namespace {

QString signedNumber(int n) {
    return n >= 0 ? QStringLiteral("+%1").arg(n) : QString::number(n);
}

// A number the app saved for the character, else the sheet's.
QVariant numberOf(const QVariantMap &c, const QString &key) {
    const QVariant app = c.value("extras").toMap().value("app").toMap().value(key);
    if (app.isValid() && !app.isNull())
        return app;
    return c.value("stats").toMap().value(key);
}

} // namespace

QVariantMap Backend::cardData(const QVariantMap &c, const QVariantMap &appearance) const {
    const QJsonObject o = QJsonObject::fromVariantMap(c);
    QVariantMap card;
    card["name"] = c.value("name").toString().trimmed();

    // Giff · Fighter 3 (Gunslinger) · Farmer
    QString species = c.value("build").toMap().value("species").toString().trimmed();
    if (species.isEmpty())
        species = appearance.value("species").toString().trimmed();
    QString background = c.value("build").toMap().value("background").toString().trimmed();
    if (background.isEmpty())
        background = appearance.value("background").toString().trimmed();
    QString classes = classLine(c);
    const QString subclass = c.value("subclass").toMap().value("name").toString().trimmed();
    if (!Character::multiclassed(o) && !subclass.isEmpty())
        classes += QStringLiteral(" (%1)").arg(subclass);
    QStringList line;
    for (const QString &part : {species, classes, background})
        if (!part.isEmpty())
            line << part;
    card["line"] = line.join(QStringLiteral(" · "));
    card["rules"] = c.value("rules").toString() == "2024" ? tr("2024 rules") : tr("2014 rules");

    // The numbers.
    QVariantList tiles;
    auto tile = [&](const QString &label, const QString &value) {
        if (!value.isEmpty())
            tiles << QVariantMap{{"label", label}, {"value", value}};
    };
    const QVariant ac = numberOf(c, "ac");
    tile(tr("Armor Class"), ac.isValid() && !ac.isNull() ? QString::number(ac.toInt()) : QString());
    const int maxHp = c.value("hp").toMap().value("max").toInt();
    tile(tr("Hit points"), maxHp > 0 ? QString::number(maxHp) : QString());
    const QVariant init = numberOf(c, "initiative");
    tile(tr("Initiative"), init.isValid() && !init.isNull() ? signedNumber(init.toInt()) : QString());
    // "30 ft. (Walking), 30 ft. (Swimming)": the first is the one that matters.
    static const QRegularExpression firstSpeed("^\\s*(\\d{1,3})\\s*ft");
    const QString speedText = numberOf(c, "speed").toString();
    const auto speed = firstSpeed.match(speedText);
    tile(tr("Speed"), speed.hasMatch() ? tr("%1 ft.").arg(speed.captured(1)) : speedText.left(12));
    const QVariant passive = numberOf(c, "passive");
    tile(tr("Passive Perception"), passive.isValid() && !passive.isNull() ? QString::number(passive.toInt()) : QString());
    tile(tr("Proficiency"), signedNumber(Character::profBonus(Character::levelOf(o))));
    card["tiles"] = tiles;

    // STR 12 (+1), from the app's numbers, else the sheet's.
    QVariantList abilities;
    const QVariantMap scores = numberOf(c, "abilities").toMap();
    for (const char *key : {"str", "dex", "con", "int", "wis", "cha"}) {
        const QVariantMap a = scores.value(key).toMap();
        if (!a.contains("score"))
            continue;
        const int score = a.value("score").toInt();
        const int mod = a.contains("mod") ? a.value("mod").toInt() : (score - 10 >= 0 ? (score - 10) / 2 : (score - 11) / 2);
        abilities << QVariantMap{{"key", QString(key)}, {"score", score}, {"mod", signedNumber(mod)}};
    }
    card["abilities"] = abilities;

    QVariantList attacks;
    for (const QVariant &v : numberOf(c, "weapons").toList()) {
        const QVariantMap w = v.toMap();
        const QString name = w.value("name").toString().trimmed().left(40);
        if (name.isEmpty())
            continue;
        attacks << QVariantMap{{"name", name},
                               {"atk", w.value("atk").isNull() || !w.contains("atk") ? QString() : signedNumber(w.value("atk").toInt())},
                               {"damage", w.value("damage").toString().trimmed().left(40)}};
        if (attacks.size() >= 6)
            break;
    }
    card["attacks"] = attacks;

    QVariantList looks;
    const QList<QPair<QString, QString>> fields{{"age", tr("Age")},     {"height", tr("Height")}, {"weight", tr("Weight")},
                                                {"eyes", tr("Eyes")},   {"skin", tr("Skin")},     {"hair", tr("Hair")}};
    static const QRegularExpression number("^\\d+$");
    for (const auto &[key, label] : fields) {
        QString value = appearance.value(key).toString().trimmed().left(40);
        if (value.isEmpty())
            continue;
        if (key == "weight" && number.match(value).hasMatch())
            value = tr("%1 lb.").arg(value);
        looks << QVariantMap{{"label", label}, {"value", value}};
    }
    card["looks"] = looks;

    // Features by where they come from, by name: the sheet's (as the
    // Features page has them, less the hidden), the builder's, and their own.
    static const QRegularExpression bookkeeping(
        "^(core .* traits|.* subclass|languages|creature type|size|speed|.*ability score improvements?)$",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression titleNoise("\\s*(\\(.*\\)|features|species traits|traits)\\s*$",
                                               QRegularExpression::CaseInsensitiveOption);
    const QStringList hidden = c.value("extras").toMap().value("hiddenFeatures").toStringList();
    QVariantList features;
    QStringList seen;
    auto group = [&](QString title, const QStringList &names) {
        QStringList kept;
        for (const QString &raw : names) {
            const QString name = raw.trimmed().left(50);
            if (name.isEmpty() || hidden.contains(name) || bookkeeping.match(name).hasMatch() || seen.contains(name, Qt::CaseInsensitive))
                continue;
            seen << name;
            kept << name;
        }
        title = title.replace(titleNoise, "").trimmed().left(40);
        if (!kept.isEmpty())
            features << QVariantMap{{"title", title}, {"names", kept}};
    };
    const QString pdf = c.value("pdf").toString();
    if (!pdf.isEmpty() && pdf == m_traitsPdf) {
        for (const QVariant &v : m_traits) {
            QStringList names;
            for (const QVariant &f : v.toMap().value("features").toList())
                names << f.toMap().value("name").toString();
            group(v.toMap().value("title").toString(), names);
        }
    } else {
        group(tr("Features"), c.value("build").toMap().value("features").toStringList());
    }
    QStringList own;
    for (const QVariant &t : c.value("extras").toMap().value("traits").toList())
        own << (t.typeId() == QMetaType::QVariantMap ? t.toMap().value("name").toString() : t.toString());
    group(tr("Their own"), own);
    card["features"] = features;
    card["about"] = appearance.value("text").toString().trimmed().left(600);

    // The full picture, else the portrait: a local file.
    const QVariantMap pictures = picturesOf(c);
    const QString picture = pictures.value("full").toString().isEmpty() ? pictures.value("portrait").toString()
                                                                         : pictures.value("full").toString();
    card["picture"] = picture.isEmpty() ? QString() : QUrl(picture).toLocalFile();
    return card;
}

// Lays the card out on `page`, in millimetres times `mm` device units.
void Backend::paintCard(QPainter &p, const QRectF &page, double mm, const QVariantMap &card) {
    const QColor ink(0x1c, 0x1c, 0x1e), soft(0x6b, 0x6b, 0x70), line(0xc8, 0xc8, 0xcc), fill(0xf2, 0xf2, 0xf4);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.fillRect(page, Qt::white);

    auto font = [&](double size, bool bold = false) {
        QFont f(QStringLiteral("sans-serif"));
        f.setPixelSize(std::max(1, int(size * mm)));
        f.setBold(bold);
        return f;
    };
    const QRectF area = page.adjusted(14 * mm, 14 * mm, -14 * mm, -12 * mm);
    double y = area.top();

    // The name, and who they are.
    p.setPen(ink);
    p.setFont(font(11, true));
    const QRectF nameBox(area.left(), y, area.width(), 13 * mm);
    p.drawText(nameBox, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
               QFontMetricsF(p.font()).elidedText(card.value("name").toString(), Qt::ElideRight, nameBox.width()));
    y += 13 * mm;
    p.setPen(soft);
    p.setFont(font(4.2));
    const QString who = QStringList{card.value("line").toString(), card.value("rules").toString()}.join(QStringLiteral(" · "));
    const QRectF whoBox(area.left(), y, area.width(), 7 * mm);
    p.drawText(whoBox, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
               QFontMetricsF(p.font()).elidedText(who, Qt::ElideRight, whoBox.width()));
    y += 9 * mm;
    p.setPen(QPen(ink, 0.6 * mm));
    p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
    y += 7 * mm;

    const double gap = 8 * mm;
    const double leftWidth = area.width() * 0.56;
    const bool hasFeatures = !card.value("features").toList().isEmpty();
    const QRectF left(area.left(), y, leftWidth, (area.bottom() - y) * (hasFeatures ? 0.66 : 1.0));
    const QRectF right(area.left() + leftWidth + gap, y, area.width() - leftWidth - gap, area.bottom() - y);

    // The picture, as large as it fits; or their initials.
    const double radius = 3 * mm;
    QImage image;
    const QString picture = card.value("picture").toString();
    if (!picture.isEmpty()) {
        QImageReader reader(picture);
        reader.setAutoTransform(true);
        image = reader.read();
    }
    QPainterPath frame;
    double pictureBottom = left.top();
    if (!image.isNull()) {
        const QSizeF fitted = QSizeF(image.size()).scaled(left.size(), Qt::KeepAspectRatio);
        const QRectF target(left.left() + (left.width() - fitted.width()) / 2, left.top(), fitted.width(), fitted.height());
        frame.addRoundedRect(target, radius, radius);
        pictureBottom = target.bottom();
        p.save();
        p.setClipPath(frame);
        p.drawImage(target, image);
        p.restore();
        p.setPen(QPen(line, 0.3 * mm));
        p.setBrush(Qt::NoBrush);
        p.drawPath(frame);
    } else {
        const QRectF box(left.left(), left.top(), left.width(), std::min(left.height(), left.width() * 4 / 3));
        frame.addRoundedRect(box, radius, radius);
        pictureBottom = box.bottom();
        p.fillPath(frame, fill);
        p.setPen(soft);
        p.setFont(font(28, true));
        QStringList words = card.value("name").toString().split(' ', Qt::SkipEmptyParts);
        QString letters = words.isEmpty() ? QStringLiteral("?") : words.first().left(1) + (words.size() > 1 ? words.last().left(1) : QString());
        p.drawText(box, Qt::AlignCenter, letters.toUpper());
    }

    // The numbers, in tiles of three.
    double ry = right.top();
    auto heading = [&](const QString &text) {
        p.setPen(soft);
        p.setFont(font(3.3, true));
        p.drawText(QRectF(right.left(), ry, right.width(), 6 * mm), Qt::AlignLeft | Qt::AlignVCenter, text.toUpper());
        ry += 7 * mm;
    };
    auto tiles = [&](const QVariantList &list, double height, double valueSize) {
        const int columns = 3;
        const double tgap = 2.5 * mm;
        const double w = (right.width() - tgap * (columns - 1)) / columns;
        for (int i = 0; i < list.size(); ++i) {
            const QVariantMap t = list.at(i).toMap();
            const QRectF box(right.left() + (i % columns) * (w + tgap), ry + (i / columns) * (height + tgap), w, height);
            QPainterPath shape;
            shape.addRoundedRect(box, 2 * mm, 2 * mm);
            p.fillPath(shape, fill);
            p.setPen(ink);
            p.setFont(font(valueSize, true));
            p.drawText(box.adjusted(0, 1.2 * mm, 0, -height * 0.38), Qt::AlignCenter, t.value("value").toString());
            p.setPen(soft);
            p.setFont(font(2.9));
            p.drawText(box.adjusted(1 * mm, height * 0.6, -1 * mm, -1 * mm), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                       t.value("label").toString());
        }
        const int rows = (int(list.size()) + columns - 1) / columns;
        ry += rows * height + std::max(0, rows - 1) * tgap + 7 * mm;
    };
    tiles(card.value("tiles").toList(), 20 * mm, 7.5);

    QVariantList abilityTiles;
    static const QHash<QString, QString> shortNames{{"str", tr("STR")}, {"dex", tr("DEX")}, {"con", tr("CON")},
                                                    {"int", tr("INT")}, {"wis", tr("WIS")}, {"cha", tr("CHA")}};
    for (const QVariant &v : card.value("abilities").toList()) {
        const QVariantMap a = v.toMap();
        abilityTiles << QVariantMap{{"value", a.value("mod")},
                                    {"label", QStringLiteral("%1 %2").arg(shortNames.value(a.value("key").toString())).arg(a.value("score").toInt())}};
    }
    if (!abilityTiles.isEmpty()) {
        heading(tr("Abilities"));
        tiles(abilityTiles, 17 * mm, 6.5);
    }

    // Attacks: name, to hit, damage.
    const QVariantList attacks = card.value("attacks").toList();
    if (!attacks.isEmpty()) {
        heading(tr("Attacks"));
        for (const QVariant &v : attacks) {
            const QVariantMap a = v.toMap();
            if (ry + 7 * mm > right.bottom())
                break;
            const QRectF row(right.left(), ry, right.width(), 6.5 * mm);
            p.setPen(ink);
            p.setFont(font(3.8, true));
            p.drawText(row.adjusted(0, 0, -right.width() * 0.55, 0), Qt::AlignLeft | Qt::AlignVCenter,
                       QFontMetricsF(p.font()).elidedText(a.value("name").toString(), Qt::ElideRight, right.width() * 0.45));
            p.setFont(font(3.8));
            p.drawText(row.adjusted(right.width() * 0.45, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter,
                       QFontMetricsF(p.font()).elidedText(
                           QStringList{a.value("atk").toString(), a.value("damage").toString()}.join("   ").trimmed(),
                           Qt::ElideRight, right.width() * 0.55));
            ry += 6.5 * mm;
            p.setPen(QPen(line, 0.2 * mm));
            p.drawLine(QPointF(right.left(), ry), QPointF(right.right(), ry));
            ry += 0.8 * mm;
        }
        ry += 6 * mm;
    }

    // How they look, as the sheet says.
    const QVariantList looks = card.value("looks").toList();
    const QString about = card.value("about").toString();
    if (!looks.isEmpty() || !about.isEmpty()) {
        heading(tr("Looks"));
        for (const QVariant &v : looks) {
            const QVariantMap l = v.toMap();
            if (ry + 6 * mm > right.bottom())
                break;
            p.setPen(soft);
            p.setFont(font(3.6));
            p.drawText(QRectF(right.left(), ry, right.width() * 0.35, 6 * mm), Qt::AlignLeft | Qt::AlignVCenter, l.value("label").toString());
            p.setPen(ink);
            p.drawText(QRectF(right.left() + right.width() * 0.35, ry, right.width() * 0.65, 6 * mm), Qt::AlignLeft | Qt::AlignVCenter,
                       QFontMetricsF(p.font()).elidedText(l.value("value").toString(), Qt::ElideRight, right.width() * 0.65));
            ry += 6 * mm;
        }
        if (!about.isEmpty() && ry + 10 * mm < right.bottom()) {
            ry += 2 * mm;
            p.setPen(ink);
            p.setFont(font(3.4));
            const QRectF aboutBox(right.left(), ry, right.width(), std::max(0.0, pictureBottom - ry));
            const QRectF used = p.boundingRect(aboutBox, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, about);
            p.drawText(aboutBox, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, about);
            ry += std::min(used.height(), aboutBox.height());
        }
    }

    // Features, across the page under both columns.
    double fy = std::max(pictureBottom, ry - 6 * mm) + 9 * mm;
    if (hasFeatures && fy + 14 * mm < area.bottom()) {
        p.setPen(soft);
        p.setFont(font(3.3, true));
        p.drawText(QRectF(area.left(), fy, area.width(), 6 * mm), Qt::AlignLeft | Qt::AlignVCenter, tr("Features").toUpper());
        fy += 8 * mm;
        const double titleWidth = 34 * mm;
        for (const QVariant &v : card.value("features").toList()) {
            const QVariantMap g = v.toMap();
            const QString names = g.value("names").toStringList().join(QStringLiteral("  ·  "));
            p.setFont(font(3.7));
            const QRectF textBox(area.left() + titleWidth, fy, area.width() - titleWidth, area.bottom() - fy);
            const QRectF used = p.boundingRect(textBox, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, names);
            if (fy + used.height() > area.bottom())
                break;
            p.setPen(ink);
            p.drawText(textBox, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, names);
            p.setFont(font(3.7, true));
            p.drawText(QRectF(area.left(), fy, titleWidth - 3 * mm, used.height()), Qt::AlignLeft | Qt::AlignTop,
                       QFontMetricsF(p.font()).elidedText(g.value("title").toString(), Qt::ElideRight, titleWidth - 3 * mm));
            fy += used.height() + 3 * mm;
        }
    }
    p.restore();
}

void Backend::makeCard() {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling)
        return;
    const QString id = c.value("id").toString();
    const QString pdf = c.value("pdf").toString();
    if (pdf.isEmpty() || !QFileInfo::exists(pdf)) {
        writeCard(id, {});
        return;
    }
    // How the sheet describes them, read first.
    run(
        "card", {"appearance", pdf},
        [this, id](const QJsonObject &reply) { writeCard(id, reply.value("appearance").toObject().toVariantMap()); },
        true, true);
}

void Backend::writeCard(const QString &id, const QVariantMap &appearance) {
    const QVariantMap c = characterWithId(id);
    if (c.isEmpty())
        return;
    QString folder = m_sheetFolder;
    if (folder.isEmpty())
        folder = QFileInfo(m_storePath).absolutePath();
    if (!QDir().mkpath(folder)) {
        fail("no-folder");
        return;
    }
    // Never over an existing file: Hollis card.pdf, then Hollis card 2.pdf.
    static const QRegularExpression unsafe("[^\\w \\-]+", QRegularExpression::UseUnicodePropertiesOption);
    QString base = c.value("name").toString();
    base = base.replace(unsafe, "").simplified().left(40);
    if (base.isEmpty())
        base = "Character";
    base = tr("%1 card").arg(base);
    QString path = folder + "/" + base + ".pdf";
    for (int n = 2; QFileInfo::exists(path) && n < 1000; ++n)
        path = folder + QStringLiteral("/%1 %2.pdf").arg(base).arg(n);

    // Letter where it's the paper people have, A4 elsewhere.
    const bool letter = QLocale().measurementSystem() == QLocale::ImperialUSSystem;
    // Written to a name of its own and then moved into place, so a card
    // that fails halfway leaves nothing behind.
    const QString partial = path + ".part";
    bool painted = false;
    {
        QPdfWriter writer(partial);
        writer.setResolution(300);
        writer.setPageSize(QPageSize(letter ? QPageSize::Letter : QPageSize::A4));
        writer.setPageMargins(QMarginsF(0, 0, 0, 0));
        writer.setTitle(tr("%1, a character card").arg(c.value("name").toString()));
        writer.setCreator(QStringLiteral("Character Keeper"));
        QPainter painter;
        if (painter.begin(&writer)) {
            const QRectF page(0, 0, writer.width(), writer.height());
            const double mm = writer.width() / (letter ? 215.9 : 210.0);
            paintCard(painter, page, mm, cardData(c, appearance));
            painted = painter.end();
        }
    }
    if (!painted || !QFile::rename(partial, path)) {
        QFile::remove(partial);
        fail("card");
        return;
    }
    setNotice({{"kind", "card"}, {"path", path}});
}
