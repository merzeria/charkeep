// Spell cards: a card for each of the character's spells, playing-card size
// (63.5 by 88.9 mm), nine to a page, to print, cut out and keep at the
// table. What each spell does comes from the wiki, looked up all at once;
// the sheet's own columns stand in where the wiki has nothing. A spell too
// long for one card goes on over the next.

#include "backend.h"
#include "character.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QRegularExpression>

namespace {

constexpr double kCardWidth = 63.5, kCardHeight = 88.9;
constexpr int kMaxSpells = 120;

QString ordinalLevel(int level) {
    if (level <= 0)
        return Backend::tr("Cantrip");
    static const char *suffix[] = {"th", "st", "nd", "rd"};
    const char *s = (level % 100 >= 11 && level % 100 <= 13) || level % 10 > 3 ? "th" : suffix[level % 10];
    return Backend::tr("%1%2 level").arg(level).arg(QString::fromLatin1(s));
}

QFont cardFont(double size, double mm, bool bold = false, bool italic = false) {
    QFont f(QStringLiteral("sans-serif"));
    f.setPixelSize(std::max(1, int(size * mm)));
    f.setBold(bold);
    f.setItalic(italic);
    return f;
}

// Where a card's text goes, inside a card at `card`.
QRectF textBoxOf(const QRectF &card, double mm, bool first) {
    const double pad = 3.5 * mm;
    const double top = first ? 33 * mm : 19 * mm;
    return QRectF(card.left() + pad, card.top() + top, card.width() - 2 * pad, card.height() - top - 7 * mm);
}

bool fits(const QString &text, const QRectF &box, const QFont &font) {
    const QFontMetricsF metrics(font);
    return metrics.boundingRect(box, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, text).height() <= box.height();
}

} // namespace

// A card or several for each spell: its text split where a card is full,
// each part with the font size it fits at.
QVariantList Backend::spellCardsFrom(const QVariantList &spells, double mm) {
    QVariantList cards;
    const QRectF probe(0, 0, kCardWidth * mm, kCardHeight * mm);
    for (const QVariant &v : spells) {
        const QVariantMap spell = v.toMap();
        const QString text = spell.value("text").toString().trimmed();
        // As large as it fits on one card, down to a size still easy to read.
        double size = 0;
        for (double s : {2.9, 2.65, 2.4, 2.2})
            if (fits(text, textBoxOf(probe, mm, true), cardFont(s, mm))) {
                size = s;
                break;
            }
        if (size > 0 || text.isEmpty()) {
            QVariantMap card = spell;
            card["part"] = text;
            card["size"] = size > 0 ? size : 2.9;
            card["first"] = true;
            cards << card;
            continue;
        }
        // Too long: as many words as fit, then the rest on the next card.
        const QStringList words = text.split(' ');
        int from = 0;
        bool first = true;
        while (from < words.size()) {
            const QFont font = cardFont(2.2, mm);
            const QRectF box = textBoxOf(probe, mm, first);
            int low = from + 1, high = int(words.size());
            while (low < high) {
                const int mid = (low + high + 1) / 2;
                // A part that goes on ends in " …", which must fit too.
                if (fits(words.mid(from, mid - from).join(' ') + (mid < words.size() ? QStringLiteral(" …") : QString()), box, font))
                    low = mid;
                else
                    high = mid - 1;
            }
            QVariantMap card = spell;
            card["part"] = words.mid(from, low - from).join(' ');
            card["size"] = 2.2;
            card["first"] = first;
            card["more"] = low < words.size();
            cards << card;
            from = low;
            first = false;
            if (cards.size() > kMaxSpells * 4)
                break;
        }
    }
    return cards;
}

void Backend::paintSpellCard(QPainter &p, const QRectF &card, double mm, const QVariantMap &c) {
    const QColor ink(0x1c, 0x1c, 0x1e), soft(0x6b, 0x6b, 0x70), line(0xb8, 0xb8, 0xbc), fill(0xf2, 0xf2, 0xf4);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const double pad = 3.5 * mm;
    QPainterPath shape;
    shape.addRoundedRect(card.adjusted(0.6 * mm, 0.6 * mm, -0.6 * mm, -0.6 * mm), 3 * mm, 3 * mm);
    p.fillPath(shape, Qt::white);
    p.setPen(QPen(line, 0.25 * mm));
    p.drawPath(shape);
    const bool first = c.value("first").toBool();

    // The level, in a disc at the corner.
    const int level = c.value("level").toInt();
    const double disc = 7 * mm;
    const QRectF badge(card.right() - pad - disc, card.top() + pad, disc, disc);
    p.setPen(Qt::NoPen);
    p.setBrush(ink);
    p.drawEllipse(badge);
    p.setPen(Qt::white);
    p.setFont(cardFont(level > 0 ? 3.8 : 2.6, mm, true));
    p.drawText(badge, Qt::AlignCenter, level > 0 ? QString::number(level) : tr("C"));

    // The name, as large as it fits.
    const QRectF nameBox(card.left() + pad, card.top() + pad - 0.5 * mm, card.width() - 2 * pad - disc - 2 * mm, 8 * mm);
    QString name = c.value("name").toString();
    if (!first)
        name = tr("%1, continued").arg(name);
    double nameSize = 4.4;
    while (nameSize > 3.0 && QFontMetricsF(cardFont(nameSize, mm, true)).horizontalAdvance(name) > nameBox.width())
        nameSize -= 0.2;
    p.setPen(ink);
    p.setFont(cardFont(nameSize, mm, true));
    p.drawText(nameBox, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
               QFontMetricsF(p.font()).elidedText(name, Qt::ElideRight, nameBox.width()));

    // "1st-level evocation", or the level when the wiki didn't say.
    QString kind = c.value("kind").toString();
    if (kind.isEmpty())
        kind = ordinalLevel(level);
    p.setPen(soft);
    p.setFont(cardFont(2.7, mm, false, true));
    p.drawText(QRectF(card.left() + pad, card.top() + pad + 7.5 * mm, nameBox.width(), 4.5 * mm),
               Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
               QFontMetricsF(p.font()).elidedText(kind, Qt::ElideRight, nameBox.width()));

    if (first) {
        // Casting time, range, components, duration: two by two.
        const QList<QPair<QString, QString>> cells{{tr("Casting time"), c.value("time").toString()},
                                                   {tr("Range"), c.value("range").toString()},
                                                   {tr("Components"), c.value("components").toString()},
                                                   {tr("Duration"), c.value("duration").toString()}};
        const double gridTop = card.top() + pad + 13 * mm;
        const double cellW = (card.width() - 2 * pad - 1.5 * mm) / 2, cellH = 7.0 * mm;
        for (int i = 0; i < cells.size(); ++i) {
            const QRectF cell(card.left() + pad + (i % 2) * (cellW + 1.5 * mm), gridTop + (i / 2) * (cellH + 1.2 * mm), cellW, cellH);
            QPainterPath box;
            box.addRoundedRect(cell, 1.5 * mm, 1.5 * mm);
            p.fillPath(box, fill);
            p.setPen(soft);
            p.setFont(cardFont(1.9, mm, true));
            p.drawText(cell.adjusted(1.5 * mm, 0.8 * mm, -1 * mm, 0), Qt::AlignLeft | Qt::AlignTop, cells[i].first.toUpper());
            p.setPen(ink);
            const QString value = cells[i].second.isEmpty() ? QStringLiteral("—") : cells[i].second;
            double size = 2.5;
            while (size > 2.0 && QFontMetricsF(cardFont(size, mm, true)).horizontalAdvance(value) > cell.width() - 2.5 * mm)
                size -= 0.1;
            p.setFont(cardFont(size, mm, true));
            p.drawText(cell.adjusted(1.5 * mm, 3.4 * mm, -1 * mm, 0), Qt::AlignLeft | Qt::AlignTop | Qt::TextSingleLine,
                       QFontMetricsF(p.font()).elidedText(value, Qt::ElideRight, cell.width() - 2.5 * mm));
        }
    }

    // What it does.
    const QRectF textBox = textBoxOf(card, mm, first);
    p.setPen(QPen(line, 0.2 * mm));
    p.drawLine(QPointF(textBox.left(), textBox.top() - 0.6 * mm), QPointF(textBox.right(), textBox.top() - 0.6 * mm));
    QString text = c.value("part").toString();
    if (c.value("more").toBool())
        text += QStringLiteral(" …");
    p.setPen(ink);
    p.setFont(cardFont(c.value("size").toDouble(), mm));
    p.drawText(textBox, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, text);

    // Whose card it is, and where the spell comes from.
    const QRectF foot(card.left() + pad, card.bottom() - pad - 3.5 * mm, card.width() - 2 * pad, 3.5 * mm);
    p.setPen(soft);
    p.setFont(cardFont(2.1, mm));
    const QString owner = c.value("owner").toString();
    const QString source = c.value("source").toString();
    p.drawText(foot, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
               QFontMetricsF(p.font()).elidedText(owner, Qt::ElideRight, foot.width() * (source.isEmpty() ? 1.0 : 0.5)));
    if (!source.isEmpty())
        p.drawText(foot, Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine,
                   QFontMetricsF(p.font()).elidedText(source, Qt::ElideRight, foot.width() * 0.48));
    p.restore();
}

void Backend::makeSpellCards(const QVariantList &chosen) {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling || chosen.isEmpty() || m_loading.contains("spellcards"))
        return;
    QVariantList spells;
    QJsonArray names;
    QStringList seen;
    for (const QVariant &v : chosen) {
        const QVariantMap s = v.toMap();
        const QString name = s.value("name").toString().simplified().left(80);
        if (name.isEmpty() || seen.contains(name.toLower()))
            continue;
        seen << name.toLower();
        spells << s;
        names.append(name);
        if (spells.size() >= kMaxSpells)
            break;
    }
    const QString id = c.value("id").toString();
    const QString rulesName = c.value("rules").toString() == "2024" ? QStringLiteral("2024") : QStringLiteral("2014");
    run("spellcards", {"spell-texts", QString::fromUtf8(QJsonDocument(names).toJson(QJsonDocument::Compact)), "--rules", rulesName},
        [this, id, spells](const QJsonObject &reply) { writeSpellCards(id, spells, reply.value("spells").toObject()); }, true);
}

void Backend::writeSpellCards(const QString &id, const QVariantList &spells, const QJsonObject &texts) {
    const QVariantMap c = characterWithId(id);
    if (c.isEmpty())
        return;
    // The wiki's text and details, with the sheet's columns where it has none.
    const QString owner = QStringLiteral("%1 · %2").arg(c.value("name").toString(), classLine(c));
    QVariantList merged;
    for (const QVariant &v : spells) {
        const QVariantMap s = v.toMap();
        const QString name = s.value("name").toString().simplified().left(80);
        const QJsonObject wiki = texts.value(name.toLower()).toObject();
        auto pick = [&](const char *wikiKey, const char *sheetKey) {
            const QString w = wiki.value(wikiKey).toString().simplified();
            return (w.isEmpty() ? s.value(sheetKey).toString().simplified() : w).left(200);
        };
        QString text = wiki.value("text").toString().trimmed();
        if (text.isEmpty())
            text = s.value("notes").toString().trimmed().isEmpty()
                       ? tr("Not found on the wiki: see the book for what it does.")
                       : s.value("notes").toString().trimmed();
        // What doesn't fit a cell leads the text: a reaction's trigger, and
        // the material a spell needs.
        QString time = pick("time", "time"), components = pick("components", "components");
        QStringList lead;
        if (const int comma = time.indexOf(','); comma > 0) {
            lead << time + (time.endsWith('.') ? "" : ".");
            time = time.left(comma);
        }
        static const QRegularExpression material("^(.*?)\\s*\\((.+)\\)\\s*$");
        if (const auto mm = material.match(components); mm.hasMatch()) {
            QString what = mm.captured(2).trimmed();
            if (!what.isEmpty())
                what[0] = what[0].toUpper();
            lead << tr("Material: %1").arg(what) + (what.endsWith('.') ? "" : ".");
            components = mm.captured(1);
        }
        if (!lead.isEmpty())
            text = lead.join(' ') + "\n\n" + text;
        QString duration = pick("duration", "duration");
        duration.replace(QRegularExpression("^Concentration,\\s*up to", QRegularExpression::CaseInsensitiveOption), tr("Conc., up to"));
        int level = s.value("level").toInt();
        static const QRegularExpression levelIn("(\\d)(?:st|nd|rd|th)?[- ]level|level (\\d)", QRegularExpression::CaseInsensitiveOption);
        const auto m = levelIn.match(wiki.value("kind").toString());
        if (s.value("level").toInt() < 0 && m.hasMatch())
            level = (m.captured(1).isEmpty() ? m.captured(2) : m.captured(1)).toInt();
        merged << QVariantMap{{"name", name},
                              {"level", std::clamp(level, 0, 9)},
                              {"kind", wiki.value("kind").toString().simplified().left(60)},
                              {"time", time},
                              {"range", pick("range", "range")},
                              {"components", components},
                              {"duration", duration},
                              {"text", text.left(6000)},
                              {"source", wiki.value("source").toString().simplified().left(40)},
                              {"owner", owner}};
    }
    std::stable_sort(merged.begin(), merged.end(), [](const QVariant &a, const QVariant &b) {
        const int la = a.toMap().value("level").toInt(), lb = b.toMap().value("level").toInt();
        if (la != lb)
            return la < lb;
        return a.toMap().value("name").toString().localeAwareCompare(b.toMap().value("name").toString()) < 0;
    });

    QString folder = m_sheetFolder;
    if (folder.isEmpty())
        folder = QFileInfo(m_storePath).absolutePath();
    if (!QDir().mkpath(folder)) {
        fail("card");
        return;
    }
    static const QRegularExpression unsafe("[^\\w \\-]+", QRegularExpression::UseUnicodePropertiesOption);
    QString base = c.value("name").toString();
    base = base.replace(unsafe, "").simplified().left(40);
    if (base.isEmpty())
        base = "Character";
    base = tr("%1 spell cards").arg(base);
    QString path = folder + "/" + base + ".pdf";
    for (int n = 2; QFileInfo::exists(path) && n < 1000; ++n)
        path = folder + QStringLiteral("/%1 %2.pdf").arg(base).arg(n);

    const bool letter = QLocale().measurementSystem() == QLocale::ImperialUSSystem;
    const QString partial = path + ".part";
    bool painted = false;
    int count = 0;
    {
        QPdfWriter writer(partial);
        writer.setResolution(300);
        writer.setPageSize(QPageSize(letter ? QPageSize::Letter : QPageSize::A4));
        writer.setPageMargins(QMarginsF(0, 0, 0, 0));
        writer.setTitle(tr("%1's spell cards").arg(c.value("name").toString()));
        writer.setCreator(QStringLiteral("Character Keeper"));
        const double mm = writer.width() / (letter ? 215.9 : 210.0);
        const QVariantList cards = spellCardsFrom(merged, mm);
        count = int(cards.size());
        QPainter painter;
        if (painter.begin(&writer)) {
            // Nine to a page, edge to edge, so one cut serves two cards.
            const double w = kCardWidth * mm, h = kCardHeight * mm;
            const double left = (writer.width() - 3 * w) / 2, top = (writer.height() - 3 * h) / 2;
            for (int i = 0; i < cards.size(); ++i) {
                if (i > 0 && i % 9 == 0)
                    writer.newPage();
                const int at = i % 9;
                paintSpellCard(painter, QRectF(left + (at % 3) * w, top + (at / 3) * h, w, h), mm, cards.at(i).toMap());
            }
            painted = painter.end();
        }
    }
    if (!painted || !QFile::rename(partial, path)) {
        QFile::remove(partial);
        fail("card");
        return;
    }
    setNotice({{"kind", "spellcards"}, {"path", path}, {"count", count}, {"spells", int(merged.size())}});
}
