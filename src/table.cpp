// At the table: XP, levels and hit points, as the bar plugin keeps them, so
// a player without the plugin (on Windows, say) can do the same here. The
// rules match the plugin's Characters.js; both work on the same list.

#include "backend.h"

#include <QRegularExpression>

namespace {

const int kMaxXp = 10000000;  // as the plugin

int levelOf(const QVariantMap &c) {
    return c.value("milestone").toBool() ? qBound(1, c.value("level").toInt(), 20)
                                         : Backend::levelForXp(c.value("xp").toInt());
}

int sheetLevelOf(const QVariantMap &c) {
    return c.contains("sheetLevel") ? qBound(1, c.value("sheetLevel").toInt(), 20) : levelOf(c);
}

} // namespace

QVariantMap Backend::applyXpInput(const QString &text, int current) {
    // Commas, dots and spaces as thousands separators are ignored.
    static const QRegularExpression separators("[\\s,.'_]");
    static const QRegularExpression form("^([+=-]?)(\\d{1,8})$");
    const auto m = form.match(QString(text).remove(separators));
    if (!m.hasMatch())
        return {{"ok", false}};
    const int n = m.captured(2).toInt();
    const QString sign = m.captured(1);
    const qint64 xp = sign == "=" ? n : sign == "-" ? qint64(current) - n : qint64(current) + n;
    return {{"ok", true}, {"xp", int(qBound<qint64>(0, xp, qint64(kMaxXp)))}};
}

QVariantMap Backend::applyLevelInput(const QString &text, int current) {
    static const QRegularExpression form("^([+=-]?)(\\d{1,2})$");
    const auto m = form.match(QString(text).remove(QRegularExpression("\\s")));
    if (!m.hasMatch())
        return {{"ok", false}};
    const int n = m.captured(2).toInt();
    const QString sign = m.captured(1);
    const int level = sign == "+" ? current + n : sign == "-" ? current - n : n;
    return {{"ok", true}, {"level", qBound(1, level, 20)}};
}

QVariantMap Backend::applyHpInput(const QString &text, const QVariantMap &hp) {
    static const QRegularExpression form("^(max|[+=t-]?)(\\d{1,4})$");
    const auto m = form.match(text.toLower().remove(QRegularExpression("\\s+")));
    if (!m.hasMatch())
        return {{"ok", false}};
    const int n = m.captured(2).toInt();
    const QString kind = m.captured(1);
    int max = hp.value("max").toInt();
    int current = hp.value("current").toInt();
    int temp = hp.value("temp").toInt();
    if (kind.isEmpty() || kind == "-") {
        // Temporary hit points soak damage first.
        const int soaked = qMin(temp, n);
        temp -= soaked;
        current = qMax(0, current - (n - soaked));
    } else if (kind == "+") {
        current = max > 0 ? qMin(max, current + n) : current + n;
    } else if (kind == "t") {
        // Temporary hit points don't stack: the higher stays.
        temp = qMax(temp, n);
    } else if (kind == "=") {
        current = max > 0 ? qMin(max, n) : n;
    } else {
        max = qMax(1, n);
        current = qMin(current, max);
    }
    return {{"ok", true}, {"hp", QVariantMap{{"max", max}, {"current", current}, {"temp", temp}}}};
}

bool Backend::giveXp(const QString &text) {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling)
        return false;
    const QString id = c.value("id").toString();
    const bool milestone = c.value("milestone").toBool();
    const QVariantMap parsed = milestone ? applyLevelInput(text, levelOf(c)) : applyXpInput(text, c.value("xp").toInt());
    if (!parsed.value("ok").toBool())
        return false;
    const bool saved = saveCharacter(id, [&](QJsonObject &o) {
        if (milestone)
            o["level"] = parsed.value("level").toInt();
        else
            o["xp"] = parsed.value("xp").toInt();
    });
    if (!saved)
        return true;
    load();
    // A level-up writes the new level itself; until one is due, the sheet
    // gets the XP straight away.
    queueSheetWrite(id, false);
    return true;
}

bool Backend::changeHp(const QString &text) {
    const QVariantMap c = character();
    if (c.isEmpty() || m_leveling)
        return false;
    const QVariantMap parsed = applyHpInput(text, c.value("hp").toMap());
    if (!parsed.value("ok").toBool())
        return false;
    const QString id = c.value("id").toString();
    if (saveCharacter(id, [&](QJsonObject &o) { o["hp"] = QJsonObject::fromVariantMap(parsed.value("hp").toMap()); })) {
        load();
        queueSheetWrite(id, true);
    }
    return true;
}

void Backend::longRest() {
    const QVariantMap c = character();
    const int max = c.value("hp").toMap().value("max").toInt();
    if (c.isEmpty() || m_leveling || max <= 0)
        return;
    const QString id = c.value("id").toString();
    if (saveCharacter(id, [&](QJsonObject &o) { o["hp"] = QJsonObject{{"max", max}, {"current", max}, {"temp", 0}}; })) {
        load();
        queueSheetWrite(id, true);
    }
}

void Backend::queueSheetWrite(const QString &id, bool soon) {
    if (!m_sheetWrites.contains(id))
        m_sheetWrites << id;
    if (soon)
        m_sheetWrite.start();
    else
        flushSheetWrites();
}

void Backend::flushSheetWrites() {
    if (m_sheetWrites.isEmpty())
        return;
    // One write at a time; the rest wait their turn.
    if (m_loading.contains("sheet-write")) {
        m_sheetWrite.start();
        return;
    }
    const QString id = m_sheetWrites.takeFirst();
    QVariantMap c;
    for (const QVariant &v : std::as_const(m_characters))
        if (v.toMap().value("id").toString() == id)
            c = v.toMap();
    const QString pdf = c.value("pdf").toString();
    // No sheet to write, or a level-up due that will write it all.
    if (pdf.isEmpty() || levelOf(c) > sheetLevelOf(c)) {
        flushSheetWrites();
        return;
    }
    QStringList args{"write", pdf, "--level", QString::number(sheetLevelOf(c)), "--class", c.value("className").toString()};
    if (c.value("milestone").toBool())
        args << "--milestone";
    else
        args << "--xp" << QString::number(c.value("xp").toInt());
    const QVariantMap hp = c.value("hp").toMap();
    if (hp.value("max").toInt() > 0)
        args << "--hp-current" << QString::number(hp.value("current").toInt()) << "--hp-temp"
             << QString::number(hp.value("temp").toInt());
    run("sheet-write", args, [this](const QJsonObject &) { flushSheetWrites(); }, true);
}

void Backend::setFilePicker(FilePicker *picker) {
    m_picker = picker;
    if (!picker)
        return;
    connect(picker, &FilePicker::openSelected, this, [this](const QUrl &url) {
        if (url.isLocalFile())
            importPdf(url.toLocalFile());
    });
    connect(picker, &FilePicker::failed, this, [this](const QString &) { fail("file-chooser"); });
}

void Backend::addFromPdf() {
    if (m_picker && !m_leveling)
        m_picker->openPdf();
}
