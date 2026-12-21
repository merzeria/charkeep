#include <QJSValue>
#include <QSettings>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPainter>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "builder.h"
#include "encounter.h"
#include "sessionlog.h"
#include "datafolder.h"
#include "settings.h"
#include "updates.h"
#include "character.h"
#include "theme.h"
#include "singleinstance.h"
#include "translator.h"
#include "syncserver.h"

#include <QEventLoop>
#include <QTcpSocket>

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

// A sheet.py stand-in: it logs each call's arguments and answers from the
// JSON files beside it, plan.json for the plan.
QString fakeHelper(const QString &directory) {
    const QString script = directory + "/sheet.sh";
    const QByteArray d = directory.toUtf8();
    write(script, "#!/bin/bash\n"
                  "printf '%s\\n' \"$*\" >> '" + d + "/calls'\n"
                  "case \"$1\" in\n"
                  "  plan) cat '" + d + "/plan.json' ;;\n"
                  "  creature) echo '{\"ok\": true, \"creature\": {\"name\": \"Goblin\", \"ac\": 15, \"hp\": 7, \"cr\": \"1/4\", \"abilities\": {\"dex\": {\"score\": 14, \"mod\": 2}, \"wis\": {\"score\": 8, \"mod\": -1}}, \"saves\": {\"dex\": 2, \"wis\": -1}, \"skills\": {\"stealth\": 6}, \"passive\": 9, \"actions\": [{\"name\": \"Scimitar\", \"kind\": \"action\", \"hit\": 4, \"damage\": \"1d6+2\", \"damageType\": \"slashing\", \"text\": \"Melee\"}]}}' ;;\n"
                  "  feats) echo '{\"ok\": true, \"feats\": [{\"name\": \"Tough\", \"category\": \"General Feats\", \"url\": \"https://dnd2024.wikidot.com/feat:tough\"}, {\"name\": \"Alert\", \"category\": \"Origin Feats\"}]}' ;;\n"
                  "  subclasses) echo '{\"ok\": true, \"subclasses\": [{\"name\": \"Champion\", \"url\": \"https://dnd2024.wikidot.com/fighter:champion\", \"rules\": \"2024\"}, {\"name\": \"Gunslinger\", \"url\": \"https://dnd5e.wikidot.com/fighter:gunslinger\", \"rules\": \"2014\"}]}' ;;\n"
                  "  features) echo '{\"ok\": true, \"subclass\": {\"name\": \"Gunslinger\", \"url\": \"https://dnd5e.wikidot.com/fighter:gunslinger\", \"homebrew\": true, \"features\": [{\"level\": 3, \"name\": \"Gunsmith\"}, {\"level\": 7, \"name\": \"Quickdraw\"}]}}' ;;\n"
                  "  spells) case \"$2\" in cleric) echo '{\"ok\": true, \"spells\": [{\"name\": \"Bless\", \"level\": 1}, {\"name\": \"Shield\", \"level\": 1}]}' ;; *) echo '{\"ok\": true, \"spells\": [{\"name\": \"Shield\", \"level\": 1}, {\"name\": \"Fireball\", \"level\": 3}]}' ;; esac ;;\n"
                  "  levelup) echo '{\"ok\": true, \"written\": {\"MaxHP\": \"46\", \"DEX\": \"20\"}, \"notes\": [\"ac\"]}' ;;\n"
                  "  stats) echo '{\"ok\": true, \"stats\": {\"maxHp\": 48, \"abilities\": {\"dex\": {\"score\": 20, \"mod\": 5}}}}' ;;\n"
                  "  species) if [ \"$2\" = Nothing ]; then echo '{\"ok\": false, \"error\": \"no-such-page\"}'; else echo '{\"ok\": true, \"species\": {\"name\": \"Giff\", \"traits\": [\"Astral Spark\", \"Firearms Mastery\", \"Hippo Build\"], \"skills\": [], \"weapons\": [\"firearms\"], \"armor\": [], \"flexible\": true, \"size\": \"Medium\", \"speed\": 30, \"speeds\": [\"swimming 30\"], \"carryLarger\": true, \"url\": \"https://dnd-5e.fandom.com/wiki/Giff_(Race)\"}}'; fi ;;\n"
                  "  background) echo '{\"ok\": true, \"background\": {\"name\": \"Haunted One\", \"skills\": [], \"tool\": \"\", \"languages\": \"Two exotic\", \"kit\": [\"Trinket\", \"Common clothes\"], \"kitGold\": 1, \"url\": \"https://dnd-5e.fandom.com/wiki/Haunted_One\"}}' ;;\n"
                  "  items) echo '{\"ok\": true, \"items\": [{\"name\": \"Cloak of Displacement\", \"attunement\": true}, {\"name\": \"Cloak of Protection\", \"attunement\": true}]}' ;;\n"
                  "  catalog) case \"$2\" in\n"
                  "    items) echo '{\"ok\": true, \"entries\": [{\"name\": \"Cloak of Displacement\", \"from\": \"fandom\", \"ref\": \"Cloak of Displacement\", \"group\": \"D&D 5e Wiki\", \"attunement\": true}, {\"name\": \"Cloak of Protection\", \"from\": \"open5e\", \"ref\": \"srd_cloak-of-protection\", \"group\": \"5e 2014 Rules\"}, {\"name\": \"Bracers of the Table\", \"from\": \"wikidot\", \"ref\": \"bracers-of-the-table\", \"group\": \"Rare\", \"rarity\": \"Rare\", \"attunement\": true}, {\"name\": \"Bad\", \"from\": \"elsewhere\", \"ref\": \"x\"}]}' ;;\n"
                  "    species) echo '{\"ok\": true, \"entries\": [{\"name\": \"Giff\", \"from\": \"fandom\", \"ref\": \"Giff (Race)\", \"group\": \"D&D 5e Wiki\"}, {\"name\": \"Mushroomfolk\", \"from\": \"open5e\", \"ref\": \"toh_mushroomfolk\", \"group\": \"Tome of Heroes\"}]}' ;;\n"
                  "    *) echo '{\"ok\": true, \"entries\": [{\"name\": \"Farmer\", \"from\": \"wikidot\", \"ref\": \"farmer\", \"group\": \"Common\"}]}' ;;\n"
                  "  esac ;;\n"
                  "  entry) case \"$8\" in\n"
                  "    items) echo '{\"ok\": true, \"entry\": {\"name\": \"Bracers of the Table\", \"attunement\": true, \"effect\": {\"ac\": 9, \"score\": {\"str\": 19}}, \"url\": \"https://dnd2024.wikidot.com/magic-item:bracers-of-the-table\", \"rarity\": \"Rare\"}}' ;;\n"
                  "    background) echo '{\"ok\": true, \"entry\": {\"name\": \"Farmer\", \"skills\": [\"animalHandling\", \"nature\"], \"tool\": \"Carpenters Tools\", \"kit\": [\"Sickle\"], \"kitGold\": 30, \"abilities\": [\"str\", \"con\", \"wis\"], \"feat\": \"Tough\", \"url\": \"https://dnd2024.wikidot.com/background:farmer\"}}' ;;\n"
                  "    *) echo '{\"ok\": true, \"entry\": {\"name\": \"Mushroomfolk\", \"traits\": [\"Clan Athlete\"], \"skills\": [\"athletics\"], \"weapons\": [], \"armor\": [], \"bonus\": {\"wis\": 2}, \"size\": \"Small\", \"speed\": 25, \"url\": \"https://open5e.com/\"}}' ;;\n"
                  "  esac ;;\n"
                  "  item) echo '{\"ok\": true, \"item\": {\"name\": \"Bracers of the Table\", \"attunement\": true, \"effect\": {\"ac\": 9, \"score\": {\"str\": 19}}, \"url\": \"https://dnd-5e.fandom.com/wiki/Bracers_of_the_Table\", \"rarity\": \"Rare\"}}' ;;\n"
                  "  read) echo '{\"ok\": true, \"name\": \"Wren Ashby\", \"className\": \"Wizard\", \"xp\": 900, \"level\": 3, \"milestone\": false, \"rules\": \"2014\"}' ;;\n"
                  "  write) echo '{\"ok\": true}' ;;\n"
                  "  spellbook) echo '{\"ok\": true, \"spells\": [{\"name\": \"Fire Bolt\", \"level\": 0}, {\"name\": \"Bless\", \"level\": 1, \"prepared\": \"P\", \"class\": \"Cleric\"}, {\"name\": \"Detect Magic [R]\", \"level\": 1, \"prepared\": \"O\"}, {\"name\": \"Aid\", \"level\": 2, \"prepared\": \"P\", \"class\": \"Cleric (Always Prepared)\"}], \"casting\": [{\"class\": \"Wizard\", \"ability\": \"INT\", \"dc\": \"13\", \"attack\": \"+5\"}], \"slots\": [4, 2, 0, 0, 0, 0, 0, 0, 0]}' ;;\n"
                  "  spell) if [ \"$2\" = Nowhere ]; then echo '{\"ok\": false, \"error\": \"no-such-page\"}'; else echo '{\"ok\": true, \"spell\": {\"kind\": \"1st-level abjuration\", \"time\": \"1 reaction\", \"range\": \"Self\", \"text\": \"An invisible barrier of magic appears.\"}}'; fi ;;\n"
                  "  traits) case \"$2\" in *archer.pdf) echo '{\"ok\": true, \"sections\": [{\"title\": \"Fighter Features\", \"features\": [{\"name\": \"Fighting Style\", \"text\": \"You gain a Fighting Style feat.\"}]}, {\"title\": \"Feats\", \"features\": [{\"name\": \"Archery\", \"text\": \"+2 to ranged attacks.\"}]}]}' ;; *) echo '{\"ok\": true, \"sections\": [{\"title\": \"Fighter Features\", \"features\": [{\"name\": \"Second Wind\", \"source\": \"PHB 91\", \"uses\": [\"2 / Long Rest\"], \"text\": \"Regain hit points.\", \"options\": []}]}, {\"title\": \"Gunslinger\", \"features\": [{\"name\": \"Trick Shots\", \"source\": \"CR\", \"uses\": [], \"text\": \"\", \"options\": [{\"name\": \"Deadeye Shot\", \"uses\": [\"Special\"], \"text\": \"Spend grit for <b>advantage</b>.\"}]}, {\"name\": \"Gunsmith\", \"source\": \"CR\", \"uses\": [], \"text\": \"Craft ammunition.\", \"options\": []}]}]}' ;; esac ;;\n"
                  "  spell-texts) echo '{\"ok\": true, \"spells\": {\"counterspell\": {\"kind\": \"3rd-level abjuration\", \"time\": \"1 reaction, which you take when you see a creature casting a spell\", \"range\": \"60 feet\", \"components\": \"S\", \"duration\": \"Instantaneous\", \"text\": \"You interrupt a spell.\", \"source\": \"PHB\"}, \"mage armor\": {\"kind\": \"1st-level abjuration\", \"time\": \"1 action\", \"components\": \"V, S, M (a piece of cured leather)\", \"duration\": \"8 hours\", \"text\": \"Base AC becomes 13 plus Dexterity.\"}, \"nowhere\": null}}' ;;\n"
                  "  apply) echo '{\"ok\": true, \"written\": {\"AC\": \"19\"}, \"notes\": [], \"stats\": {\"ac\": 19, \"maxHp\": 36}}' ;;\n"
                  "  fill) echo '{\"ok\": true, \"path\": \"'\"$2\"'\", \"notes\": [], \"stats\": {\"ac\": 12, \"maxHp\": 8}}' ;;\n"
                  "esac\n");
    QFile::setPermissions(script, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return script;
}

// A file chooser that only counts how often it was asked.
class FakePicker : public FilePicker {
public:
    int asked = 0;
    void openPdf() override { ++asked; }
    void openImage() override { ++images; }
    void openFolder() override { ++folders; }
    int images = 0;
    int folders = 0;
};

// A fighter at level 3 going to 4: an ASI, and a subclass the app doesn't
// know yet.
const QByteArray kFighterPlan = R"({"ok": true, "plan": {"rules": "2024", "className": "Fighter", "from": 3, "to": 4,
    "hitDie": 10, "conMod": 2, "conKnown": true, "hpExtraPerLevel": 2, "hpExtraFrom": ["Tough"], "hpAverage": 10,
    "hpRoll": "1d10+4", "profFrom": 2, "profTo": 2, "subclassLevel": 3, "spellList": "", "spellMax": 0,
    "abilities": {"str": 12, "dex": 18, "con": 15, "int": 11, "wis": 16, "cha": 19},
    "levels": [{"level": 4, "features": ["Ability Score Improvement"], "changes": []}],
    "slots": null, "reminders": [{"kind": "asi", "level": 4}], "url": "https://dnd2024.wikidot.com/fighter:main"}})";

const QByteArray kStore = R"({"version": 1, "characters": [
    {"id": "hollis", "name": "Hollis", "className": "Fighter", "xp": 0, "milestone": true, "level": 3,
     "rules": "2024", "sheetLevel": 3, "pdf": "/sheets/hollis.pdf", "hp": {"max": 36, "current": 30, "temp": 0},
     "custom": "keep"},
    {"id": "mira", "name": "Mira", "className": "Wizard", "xp": 1000, "milestone": false, "sheetLevel": 2, "pdf": ""},
    {"id": "tove", "name": "Tove", "className": "Rogue", "xp": 1000, "milestone": false, "sheetLevel": 3, "pdf": ""},
    {"id": "BAD ID", "name": "Skipped"}]})";

struct Table {
    QTemporaryDir dir;
    QString store() const { return dir.filePath("characters.json"); }
    QStringList helper() const { return {"/bin/bash", dir.filePath("sheet.sh")}; }
    QString calls() const {
        QFile file(dir.filePath("calls"));
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
    }
    QJsonObject character(const QString &id) const {
        QFile file(store());
        if (!file.open(QIODevice::ReadOnly))
            return {};
        for (const auto &c : QJsonDocument::fromJson(file.readAll()).object().value("characters").toArray())
            if (c.toObject().value("id").toString() == id)
                return c.toObject();
        return {};
    }
    Table() {
        write(store(), kStore);
        write(dir.filePath("plan.json"), kFighterPlan);
        fakeHelper(dir.path());
    }
};

// The window, loaded as the app loads it, with a temp language file so a
// desktop in Danish doesn't change the strings.
struct Window {
    QTemporaryDir dir;
    Translator translator{dir.path() + "/language"};
    Theme theme{dir.path()};
    Table table;
    Backend backend{table.store(), table.helper()};
    Builder builder{&backend};
    QQmlApplicationEngine engine;
    QStringList warnings;
    QQuickWindow *window = nullptr;
    Window() {
        QCoreApplication::installTranslator(&translator);
        QObject::connect(&engine, &QQmlEngine::warnings, [this](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("builder", &builder);
        engine.load(QUrl("qrc:/Main.qml"));
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    }
    ~Window() { QCoreApplication::removeTranslator(&translator); }
    void type(const QString &text) {
        for (const QChar c : text)
            QTest::keyClick(window, c.toLatin1());
    }
};

} // namespace

// One request to the phone sync, as the phone app makes it: {status, body}.
struct SyncReply {
    int status = 0;
    QByteArray body;
};

static SyncReply syncRequest(int port, const QByteArray &method, const QByteArray &target, const QByteArray &code,
                             const QByteArray &body = {}) {
    QTcpSocket socket;
    QByteArray received;
    QEventLoop loop;
    QObject::connect(&socket, &QTcpSocket::readyRead, &loop, [&] { received += socket.readAll(); });
    QObject::connect(&socket, &QTcpSocket::disconnected, &loop, &QEventLoop::quit);
    QObject::connect(&socket, &QTcpSocket::connected, &loop, [&] {
        socket.write(method + " " + target + " HTTP/1.1\r\nHost: x\r\nX-Omasheet-Code: " + code +
                     "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
    });
    QObject::connect(&socket, &QTcpSocket::errorOccurred, &loop, [&](QAbstractSocket::SocketError e) {
        if (e != QAbstractSocket::RemoteHostClosedError)
            loop.quit();
    });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    socket.connectToHost(QHostAddress::LocalHost, port);
    loop.exec();
    received += socket.readAll();
    SyncReply reply;
    const int end = received.indexOf("\r\n\r\n");
    reply.status = received.mid(9, 3).toInt();
    reply.body = end >= 0 ? received.mid(end + 4) : QByteArray();
    return reply;
}

class CharKeepTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void syncsWithAPhoneThatKnowsTheCode() {
        Table table;
        Backend backend(table.store(), table.helper());
        const int port = 52790 + QRandomGenerator::global()->bounded(1000, 5000);
        SyncServer server(table.store(), nullptr, port);
        server.setCode("123456");
        QVERIFY(server.start());
        QVERIFY(server.running());

        // Without the code: nothing.
        QCOMPARE(syncRequest(port, "GET", "/omasheet/store", "000000").status, 403);

        SyncReply got = syncRequest(port, "GET", "/omasheet/store", "123456");
        QCOMPARE(got.status, 200);
        const QJsonObject list = QJsonDocument::fromJson(got.body).object();
        QVERIFY(list.value("store").toString().contains("Hollis"));
        const QByteArray hash = list.value("hash").toString().toLatin1();

        // The merged list goes back only onto the list it was made from.
        QJsonObject store = QJsonDocument::fromJson(list.value("store").toString().toUtf8()).object();
        QJsonArray characters = store.value("characters").toArray();
        QJsonObject hollis = characters[0].toObject();
        hollis["hp"] = QJsonObject{{"max", 30}, {"current", 7}, {"temp", 0}};
        characters[0] = hollis;
        store["characters"] = characters;
        const QByteArray merged = QJsonDocument(store).toJson();
        QCOMPARE(syncRequest(port, "PUT", "/omasheet/store?base=stale", "123456", merged).status, 409);
        QCOMPARE(syncRequest(port, "PUT", "/omasheet/store?base=" + hash, "123456", "[]").status, 400);
        QSignalSpy replaced(&server, &SyncServer::storeReplaced);
        QCOMPARE(syncRequest(port, "PUT", "/omasheet/store?base=" + hash, "123456", merged).status, 200);
        QCOMPARE(replaced.count(), 1);
        QFile written(table.store());
        QVERIFY(written.open(QIODevice::ReadOnly));
        QCOMPARE(written.readAll(), merged);
        // And it was backed up first.
        QVERIFY(!DataFolder::list(QFileInfo(table.store()).absolutePath()).isEmpty());

        // Files: a new sheet is taken, never one over another, and only
        // sheets and pictures in the folder.
        QCOMPARE(syncRequest(port, "PUT", "/omasheet/file?path=W%C3%A6sk.pdf", "123456", "%PDF-1.4 x").status, 200);
        QCOMPARE(syncRequest(port, "PUT", "/omasheet/file?path=W%C3%A6sk.pdf", "123456", "%PDF-1.4 y").status, 409);
        got = syncRequest(port, "GET", "/omasheet/file?path=W%C3%A6sk.pdf", "123456");
        QCOMPARE(got.status, 200);
        QCOMPARE(got.body, QByteArray("%PDF-1.4 x"));
        QVERIFY(QJsonDocument::fromJson(syncRequest(port, "GET", "/omasheet/store", "123456").body)
                    .object().value("have").toArray().contains(QString::fromUtf8("Wæsk.pdf")));
        QCOMPARE(syncRequest(port, "GET", "/omasheet/file?path=../secret.pdf", "123456").status, 400);
        QCOMPARE(syncRequest(port, "GET", "/omasheet/file?path=characters.json", "123456").status, 400);
        QCOMPARE(syncRequest(port, "PUT", "/omasheet/file?path=pictures/hollis-token-1.png", "123456", "png").status, 200);
        QCOMPARE(syncRequest(port, "GET", "/omasheet/file?path=pictures/../characters.json", "123456").status, 400);

        QCOMPARE(syncRequest(port, "POST", "/omasheet/done", "123456").status, 200);
        QCOMPARE(server.status(), QString("synced"));
        server.stop();
        QVERIFY(!server.running());
        QVERIFY(server.code().isEmpty());
    }

    void stopsSyncingAfterTooManyWrongCodes() {
        Table table;
        const int port = 52790 + QRandomGenerator::global()->bounded(5000, 9000);
        SyncServer server(table.store(), nullptr, port);
        server.setCode("123456");
        QVERIFY(server.start());
        for (int i = 0; i < SyncServer::kMaxTries; ++i)
            QCOMPARE(syncRequest(port, "GET", "/omasheet/store", QByteArray::number(100000 + i)).status, 403);
        QVERIFY(!server.running());
        QCOMPARE(server.status(), QString("tooManyTries"));
        QVERIFY(!SyncServer::allowedPath("/etc/passwd.pdf"));
        QVERIFY(!SyncServer::allowedPath(".hidden.pdf"));
        QVERIFY(!SyncServer::allowedPath("sub/dir.pdf"));
        QVERIFY(SyncServer::allowedPath("Gunnår 2.pdf"));
        QVERIFY(!SyncServer::allowedPath("pictures/x-photo-1.png"));
    }

    void readsTheCharactersAndWhatIsDue() {
        Table table;
        Backend backend(table.store(), table.helper());
        QCOMPARE(backend.characters().size(), 3);
        QCOMPARE(backend.character().value("name").toString(), QString("Hollis"));
        // A milestone character levels when the table says so.
        QCOMPARE(backend.targetLevel(), 4);
        backend.selectId("mira");
        QVERIFY(backend.character().value("due").toBool());
        QCOMPARE(backend.targetLevel(), 3);
        // 1000 XP is level 3, which Tove's sheet already shows.
        backend.selectId("tove");
        QCOMPARE(backend.targetLevel(), 0);
        QCOMPARE(backend.xpNeeded(), 1700);
    }

    void followsTheStoreWhenThePluginWrites() {
        Table table;
        Backend backend(table.store(), table.helper());
        QByteArray changed = kStore;
        changed.replace("\"Hollis\"", "\"Hollis the Bold\"");
        QVERIFY(write(table.store() + ".new", changed));
        QVERIFY(QFile::remove(table.store()));
        QVERIFY(QFile::rename(table.store() + ".new", table.store()));
        QTRY_COMPARE(backend.character().value("name").toString(), QString("Hollis the Bold"));
    }

    void givesThePluginItsNumbers() {
        Table table;
        Backend backend(table.store(), table.helper());
        // A list without them gets them once, and then stays as it is.
        QTRY_VERIFY(table.character("mira").value("extras").toObject().contains("app"));
        QTest::qWait(600);
        const QDateTime settled = QFileInfo(table.store()).lastModified();
        QTest::qWait(600);
        QCOMPARE(QFileInfo(table.store()).lastModified(), settled);
        QCOMPARE(table.character("hollis").value("custom").toString(), QString("keep"));

        // What's carried in the app is what the plugin rolls.
        backend.selectId("mira");
        backend.addEquipment({{"kind", "weapon"}, {"name", "Pistol"}});
        QTRY_VERIFY(!table.character("mira").value("extras").toObject().value("app").toObject().value("weapons")
                         .toArray().isEmpty() &&
                    table.character("mira").value("extras").toObject().value("app").toObject().value("weapons")
                            .toArray().first().toObject().value("name").toString() == "Pistol");
        const QJsonObject app = table.character("mira").value("extras").toObject().value("app").toObject();
        const QJsonObject pistol = app.value("weapons").toArray().first().toObject();
        QVERIFY(pistol.value("damage").toString().startsWith("1d10"));
        QCOMPARE(app.value("level").toInt(), 2);
        QCOMPARE(app.value("weapons").toArray().last().toObject().value("name").toString(), QString("Unarmed Strike"));
        QVERIFY(app.value("skills").toObject().contains("arcana"));
        QVERIFY(app.contains("spellDc"));

        // Levelled up elsewhere: the numbers follow.
        QByteArray store;
        {
            QFile file(table.store());
            QVERIFY(file.open(QIODevice::ReadOnly));
            store = file.readAll();
        }
        QJsonObject root = QJsonDocument::fromJson(store).object();
        QJsonArray list = root.value("characters").toArray();
        for (int i = 0; i < list.size(); ++i) {
            QJsonObject c = list[i].toObject();
            if (c.value("id") == "mira") {
                c["sheetLevel"] = 3;
                list[i] = c;
            }
        }
        root["characters"] = list;
        QVERIFY(write(table.store() + ".new", QJsonDocument(root).toJson()));
        QVERIFY(QFile::remove(table.store()));
        QVERIFY(QFile::rename(table.store() + ".new", table.store()));
        QTRY_COMPARE(table.character("mira").value("extras").toObject().value("app").toObject().value("level").toInt(), 3);
    }

    void stepsFollowThePlan() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.startLevelUp();
        QVERIFY(backend.leveling());
        // A 2024 fighter going to level 4 masters a fourth weapon.
        QTRY_COMPARE(backend.steps(), QStringList({"class", "hp", "asi", "subclass", "mastery", "review"}));
        QTRY_COMPARE(backend.feats().size(), 2);
        QTRY_COMPARE(backend.subclasses().size(), 2);
        QVERIFY(table.calls().contains("plan /sheets/hollis.pdf --class Fighter --rules 2024 --from 3 --to 4"));
        QVERIFY(backend.canGoOn());   // the class it has
        backend.next();
        QVERIFY(!backend.canGoOn());
        backend.cancelLevelUp();
        QVERIFY(!backend.leveling());
    }

    void aRollStands() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.startLevelUp();
        QTRY_VERIFY(backend.steps().size() > 1);
        backend.next();   // past the class: the one it has
        backend.chooseHp("roll");
        const QVariantMap hp = backend.choices().value("hp").toMap();
        QCOMPARE(hp.value("how").toString(), QString("roll"));
        QVERIFY(hp.value("face").toInt() >= 1 && hp.value("face").toInt() <= 10);
        QCOMPARE(hp.value("gain").toInt(), hp.value("face").toInt() + 4);
        backend.chooseHp("average");
        QCOMPARE(backend.choices().value("hp").toMap(), hp);
        QVERIFY(backend.canGoOn());
    }

    void abilityPointsStayInBudget() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.startLevelUp();
        QTRY_VERIFY(backend.steps().size() > 1);
        backend.next();   // past the class: the one it has
        backend.chooseHp("average");
        backend.next();
        QCOMPARE(backend.stepName(), QString("asi"));
        // Charisma 19 takes one point, not two.
        backend.changeAbility("cha", 1);
        backend.changeAbility("cha", 1);
        QCOMPARE(backend.choices().value("asi").toMap().value("cha").toInt(), 1);
        QVERIFY(!backend.canGoOn());
        backend.changeAbility("dex", 1);
        QCOMPARE(backend.pointsLeft(), 0);
        backend.changeAbility("str", 1);
        QVERIFY(!backend.choices().value("asi").toMap().contains("str"));
        QVERIFY(backend.canGoOn());
        // A feat brings at most one point, and needs a name.
        backend.setAsiMode("feat");
        QCOMPARE(backend.pointsLeft(), 1);
        QVERIFY(!backend.canGoOn());
        backend.chooseFeat({{"name", "Tough"}});
        QVERIFY(backend.canGoOn());
    }

    void writesTheChoicesAndKeepsTheStore() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.startLevelUp();
        QTRY_VERIFY(backend.steps().size() > 1);
        backend.next();   // past the class: the one it has
        backend.chooseHp("average");
        backend.next();
        backend.changeAbility("dex", 1);
        backend.changeAbility("dex", 1);
        backend.next();
        QCOMPARE(backend.stepName(), QString("subclass"));
        backend.chooseSubclass("Gunslinger");
        QTRY_VERIFY(backend.canGoOn());
        // Picked late, so its level-3 features are already on the sheet.
        QCOMPARE(backend.choices().value("subclass").toMap().value("new").toBool(), false);
        backend.next();
        // Hollis has no masteries on record: all four of level 4 are open,
        // and none hold the level-up back.
        QCOMPARE(backend.stepName(), QString("mastery"));
        QCOMPARE(backend.levelMasteryCount(), 4);
        QVERIFY(backend.canGoOn());
        QStringList offered;
        for (const QVariant &o : backend.levelMasteryOptions())
            offered << o.toMap().value("weapon").toString();
        QVERIFY(offered.contains("Longsword"));
        QVERIFY(offered.contains("Semiautomatic Pistol"));   // a 2024 firearm
        QVERIFY(!offered.contains("Rifle, automatic"));       // the 2014 name
        backend.toggleLevelMastery("Longsword");
        backend.toggleLevelMastery("Not A Weapon");
        QCOMPARE(backend.choices().value("masteries").toStringList(), QStringList{"Longsword"});
        backend.next();
        QCOMPARE(backend.stepName(), QString("review"));
        backend.next();
        QTRY_VERIFY(backend.result().value("ok").toBool());
        QVERIFY(!backend.leveling());

        const QString call = table.calls().split('\n').filter("levelup").value(0);
        QVERIFY2(call.contains("--hp-gain 10 --milestone --hp-current 40 --hp-temp 0"), qPrintable(call));
        QVERIFY2(call.contains("\"asi\":{\"dex\":2}"), qPrintable(call));
        QVERIFY2(call.contains("\"name\":\"Gunslinger\""), qPrintable(call));
        QVERIFY2(call.contains("\"masteries\":[{\"mastery\":\"Sap\",\"weapon\":\"Longsword\"}]"), qPrintable(call));
        const QJsonArray kept = table.character("hollis").value("build").toObject().value("masteries").toArray();
        QCOMPARE(kept.size(), 1);
        QCOMPARE(kept.at(0).toObject().value("mastery").toString(), QString("Sap"));
        QCOMPARE(backend.result().value("notes").toList(), QVariantList({"ac"}));

        // The stats read back from the sheet set the maximum: 36 + 10, then 48.
        QTRY_COMPARE(table.character("hollis").value("hp").toObject().value("max").toInt(), 48);
        const QJsonObject hollis = table.character("hollis");
        QCOMPARE(hollis.value("sheetLevel").toInt(), 4);
        QCOMPARE(hollis.value("level").toInt(), 4);
        QCOMPARE(hollis.value("hp").toObject().value("current").toInt(), 42);
        QCOMPARE(hollis.value("subclass").toObject().value("name").toString(), QString("Gunslinger"));
        QCOMPARE(hollis.value("custom").toString(), QString("keep"));
        QCOMPARE(table.character("mira").value("name").toString(), QString("Mira"));
    }

    void levelUpIntoANewClass() {
        Table table;
        QVERIFY(write(table.dir.filePath("plan.json"), QByteArray(kFighterPlan).replace("\"to\": 4", "\"to\": 1")
                                                                     .replace("\"from\": 3", "\"from\": 0")
                                                                     .replace("\"reminders\": [{\"kind\": \"asi\", \"level\": 4}]", "\"reminders\": []")
                                                                     .replace("\"subclassLevel\": 3", "\"subclassLevel\": 0")));
        // Mira, a wizard 2 without a sheet, takes up fighting.
        Backend backend(table.store(), table.helper());
        backend.selectId("mira");
        backend.startLevelUp();
        QTRY_VERIFY(backend.steps().size() > 1);
        const QVariantList options = backend.levelClassOptions();
        QCOMPARE(options.first().toMap().value("name").toString(), QString("Wizard"));
        QVERIFY(options.first().toMap().value("chosen").toBool());
        QVariantMap fighter;
        for (const QVariant &o : options)
            if (o.toMap().value("name") == "Fighter")
                fighter = o.toMap();
        QVERIFY(!fighter.value("own").toBool());
        QVERIFY(fighter.value("missing").toStringList().contains("int"));   // the wizard's own 13, at 10
        backend.chooseLevelClass("Fighter");
        QTRY_VERIFY(table.calls().contains("plan - --class Fighter --rules 2014 --from 0 --to 1"));
        QTRY_COMPARE(backend.steps(), QStringList({"class", "hp", "review"}));
        backend.next();
        backend.chooseHp("average");
        backend.next();
        backend.next();
        QTRY_VERIFY(backend.result().value("ok").toBool());
        const QJsonObject mira = table.character("mira");
        QCOMPARE(mira.value("sheetLevel").toInt(), 3);
        QCOMPARE(mira.value("className").toString(), QString("Wizard"));
        QCOMPARE(mira.value("build").toObject().value("classes").toArray(),
                 (QJsonArray{QJsonObject{{"name", "Wizard"}, {"level", 2}}, QJsonObject{{"name", "Fighter"}, {"level", 1}}}));
        QCOMPARE(backend.classLine(backend.character()), QString("Wizard 2 / Fighter 1"));

        // Hollis, a fighter 3 with a sheet, takes a level of wizard: the
        // sheet gets every class and the proficiency bonus of level 4.
        backend.selectId("hollis");
        backend.startLevelUp();
        QTRY_VERIFY(backend.steps().size() > 1);
        backend.chooseLevelClass("Wizard");
        QTRY_VERIFY(table.calls().contains("plan /sheets/hollis.pdf --class Wizard --rules 2024 --from 0 --to 1"));
        QTRY_COMPARE(backend.steps(), QStringList({"class", "hp", "review"}));
        backend.next();
        backend.chooseHp("average");
        backend.next();
        backend.next();
        QTRY_VERIFY(backend.result().value("ok").toBool());
        QString call;
        for (const QString &line : table.calls().split('\n'))
            if (line.startsWith("levelup"))
                call = line;
        QVERIFY2(call.contains("--class Wizard --rules 2024 --from 0 --to 1"), qPrintable(call));
        QVERIFY2(call.contains("--total 4 --class-text Fighter 3 / Wizard 1"), qPrintable(call));
        QCOMPARE(table.character("hollis").value("build").toObject().value("classes").toArray().size(), 2);
        QCOMPARE(table.character("hollis").value("sheetLevel").toInt(), 4);
    }

    void newClassBringsASkill() {
        Table table;
        QVERIFY(write(table.dir.filePath("plan.json"), QByteArray(kFighterPlan).replace("\"to\": 4", "\"to\": 1")
                                                                     .replace("\"from\": 3", "\"from\": 0")
                                                                     .replace("\"reminders\": [{\"kind\": \"asi\", \"level\": 4}]", "\"reminders\": []")
                                                                     .replace("\"subclassLevel\": 3", "\"subclassLevel\": 0")));
        // Mira, without a sheet, takes up roguery: one rogue skill.
        Backend backend(table.store(), table.helper());
        backend.selectId("mira");
        backend.startLevelUp();
        QTRY_VERIFY(backend.steps().size() > 1);
        backend.chooseLevelClass("Rogue");
        QTRY_COMPARE(backend.steps(), QStringList({"class", "skill", "hp", "review"}));
        QCOMPARE(backend.levelClass(), QString("Rogue"));
        backend.next();
        QCOMPARE(backend.stepName(), QString("skill"));
        QVERIFY(!backend.canGoOn());
        QStringList keys;
        for (const QVariant &o : backend.levelSkillOptions())
            keys << o.toMap().value("key").toString();
        QVERIFY(keys.contains("stealth"));
        QVERIFY(!keys.contains("arcana"));   // not a rogue's
        backend.chooseLevelSkill("arcana");
        QVERIFY(!backend.canGoOn());
        backend.chooseLevelSkill("stealth");
        QVERIFY(backend.canGoOn());
        backend.next();
        backend.chooseHp("average");
        backend.next();
        backend.next();
        QTRY_VERIFY(backend.result().value("ok").toBool());
        QCOMPARE(backend.derived().value("skills").toMap().value("stealth").toMap().value("prof").toInt(), 1);

        // Hollis, with a sheet, takes a level of ranger: the sheet's told.
        backend.selectId("hollis");
        backend.startLevelUp();
        QTRY_VERIFY(backend.steps().size() > 1);
        backend.chooseLevelClass("Ranger");
        QTRY_COMPARE(backend.steps(), QStringList({"class", "skill", "hp", "mastery", "review"}));
        backend.next();
        backend.chooseLevelSkill("survival");
        backend.next();
        backend.chooseHp("average");
        backend.next();
        backend.next();
        backend.next();
        QTRY_VERIFY(backend.result().value("ok").toBool());
        QString call;
        for (const QString &line : table.calls().split('\n'))
            if (line.startsWith("levelup"))
                call = line;
        QVERIFY2(call.contains("\"skills\":[\"survival\"]"), qPrintable(call));

        // A class the character has brings none.
        backend.startLevelUp();
        QTRY_VERIFY(backend.steps().size() > 1);
        QVERIFY(!backend.steps().contains("skill"));
    }

    void spellbookListsEveryClass() {
        Table table;
        // Mira: a wizard 2 who took a level of cleric, without a sheet.
        QJsonObject root = QJsonDocument::fromJson(kStore).object();
        QJsonArray list = root.value("characters").toArray();
        QJsonObject mira = list[1].toObject();
        mira["sheetLevel"] = 3;
        mira["build"] = QJsonObject{{"classes", QJsonArray{QJsonObject{{"name", "Wizard"}, {"level", 2}},
                                                           QJsonObject{{"name", "Cleric"}, {"level", 1}}}}};
        list[1] = mira;
        root["characters"] = list;
        QVERIFY(write(table.store(), QJsonDocument(root).toJson()));
        Backend backend(table.store(), table.helper());
        backend.selectId("mira");
        backend.loadSpellbook();
        QTRY_COMPARE(backend.classSpells().size(), 3);
        QVERIFY(table.calls().contains("spells wizard --rules 2014"));
        QVERIFY(table.calls().contains("spells cleric --rules 2014"));
        QMap<QString, QStringList> classes;
        for (const QVariant &v : backend.classSpells())
            classes[v.toMap().value("name").toString()] = v.toMap().value("classes").toStringList();
        QCOMPARE(classes.value("Shield"), (QStringList{"Wizard", "Cleric"}));
        QCOMPARE(classes.value("Bless"), QStringList{"Cleric"});
        QCOMPARE(classes.value("Fireball"), QStringList{"Wizard"});
        // Added from the list, a spell keeps the class it's cast through.
        QCOMPARE(backend.addSpell(backend.classSpells().at(2).toMap()), QString());
        const QJsonArray own = table.character("mira").value("extras").toObject().value("spellbook").toObject().value("own").toArray();
        QCOMPARE(own.at(0).toObject().value("class").toString(), QString("Cleric"));
        // Both cast: a line for each.
        QCOMPARE(backend.derived().value("castings").toList().size(), 2);
    }

    void windowPreparesOnlyWhatItsClassPrepares() {
        Window w;
        QVERIFY(w.window && QTest::qWaitForWindowExposed(w.window));
        // Mira: wizard 2 / sorcerer 1, a spell added for each.
        QJsonObject root = QJsonDocument::fromJson(kStore).object();
        QJsonArray list = root.value("characters").toArray();
        QJsonObject mira = list[1].toObject();
        mira["sheetLevel"] = 3;
        mira["build"] = QJsonObject{{"classes", QJsonArray{QJsonObject{{"name", "Wizard"}, {"level", 2}},
                                                           QJsonObject{{"name", "Sorcerer"}, {"level", 1}}}}};
        mira["extras"] = QJsonObject{{"spellbook", QJsonObject{{"own", QJsonArray{
            QJsonObject{{"name", "Shield"}, {"level", 1}, {"class", "Wizard"}},
            QJsonObject{{"name", "Chromatic Orb"}, {"level", 1}, {"class", "Sorcerer"}}}}}}};
        list[1] = mira;
        root["characters"] = list;
        QVERIFY(write(w.table.store() + ".new", QJsonDocument(root).toJson()));
        QVERIFY(QFile::remove(w.table.store()));
        QVERIFY(QFile::rename(w.table.store() + ".new", w.table.store()));
        QTRY_COMPARE(w.backend.characters().at(1).toMap().value("sheetLevel").toInt(), 3);
        w.backend.selectId("mira");
        w.window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        QTest::keyClick(w.window, Qt::Key_M);
        auto *page = w.window->findChild<QObject *>("spellsView");
        QVERIFY(page);
        const auto prepared = [&](const char *name, const char *cls) {
            QVariant r;
            const QVariant spell = QVariantMap{{"name", name}, {"level", 1}, {"class", cls}};
            QMetaObject::invokeMethod(page, "isPrepared", Q_RETURN_ARG(QVariant, r), Q_ARG(QVariant, spell));
            return r.toBool();
        };
        QTRY_VERIFY(page->property("severalClasses").toBool());
        QVERIFY(!prepared("Shield", "Wizard"));          // a wizard prepares hers
        QVERIFY(prepared("Chromatic Orb", "Sorcerer"));  // a sorcerer's are always ready
        QCOMPARE(page->property("castings").toList().size(), 2);
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    void withoutASheetOnlyTheListChanges() {
        Table table;
        QVERIFY(write(table.dir.filePath("plan.json"), QByteArray(kFighterPlan).replace("\"to\": 4", "\"to\": 3")
                                                                     .replace("\"from\": 3", "\"from\": 2")
                                                                     .replace("\"reminders\": [{\"kind\": \"asi\", \"level\": 4}]", "\"reminders\": []")
                                                                     .replace("\"subclassLevel\": 3", "\"subclassLevel\": 0")));
        Backend backend(table.store(), table.helper());
        backend.selectId("mira");
        backend.startLevelUp();
        QTRY_COMPARE(backend.steps(), QStringList({"class", "hp", "review"}));
        backend.next();
        backend.chooseHp("average");
        backend.next();
        backend.next();
        QTRY_VERIFY(backend.result().value("ok").toBool());
        QVERIFY(!table.calls().contains("levelup"));
        QCOMPARE(backend.result().value("notes").toList(), QVariantList({"no-sheet"}));
        QCOMPARE(table.character("mira").value("sheetLevel").toInt(), 3);
    }

    void armorClassAndAttacksFollowTheGear() {
        // A 2024 fighter in chain mail with a shield and the Defense style,
        // a +1 longsword, and a pistol.
        QJsonObject c{{"className", "Fighter"}, {"rules", "2024"}, {"level", 3}, {"sheetLevel", 3},
                      {"build", QJsonObject{{"abilities", QJsonObject{{"str", 16}, {"dex", 14}, {"con", 14},
                                                                      {"int", 8}, {"wis", 12}, {"cha", 10}}},
                                            {"styles", QJsonArray{"Defense"}}}},
                      {"equipment", QJsonObject{
                           {"armor", QJsonObject{{"name", "Chain Mail"}, {"magic", 0}}},
                           {"shield", QJsonObject{{"magic", 0}}},
                           {"weapons", QJsonArray{QJsonObject{{"name", "Longsword"}, {"magic", 1}},
                                                  QJsonObject{{"name", "Pistol"}}}},
                           {"coins", QJsonObject{{"gp", 100}}}}}};
        QJsonObject d = Character::derive(c);
        QCOMPARE(d.value("ac").toInt(), 16 + 2 + 1);
        const QJsonArray attacks = d.value("attacks").toArray();
        QCOMPARE(attacks.size(), 3);
        QCOMPARE(attacks[0].toObject().value("name").toString(), QString("Longsword +1"));
        QCOMPARE(attacks[0].toObject().value("bonus").toString(), QString("+6"));
        QCOMPARE(attacks[0].toObject().value("damage").toString(), QString("1d8+4 slashing"));
        QVERIFY(attacks[0].toObject().value("notes").toString().contains("Mastery: Sap"));
        QCOMPARE(attacks[1].toObject().value("bonus").toString(), QString("+4"));
        QCOMPARE(attacks[1].toObject().value("damage").toString(), QString("1d10+2 piercing"));
        QCOMPARE(attacks[2].toObject().value("name").toString(), QString("Unarmed Strike"));
        QCOMPARE(attacks[2].toObject().value("damage").toString(), QString("4 bludgeoning"));
        // 55 + 6 + 3 + 3 pounds, and 100 coins weigh 2.
        QCOMPARE(d.value("weightCarried").toDouble(), 69.0);
        QCOMPARE(d.value("capacity").toInt(), 240);
        QVERIFY(d.value("warnings").toArray().contains("stealth-disadvantage"));
        QVERIFY(d.value("warnings").toArray().contains("armor-strength:13") == false);

        // Too weak for plate; Archery for a bow; a wizard has no martial training.
        c["equipment"] = QJsonObject{{"armor", QJsonObject{{"name", "Plate Armor"}}},
                                     {"weapons", QJsonArray{QJsonObject{{"name", "Longbow"}}}}};
        c["build"] = QJsonObject{{"abilities", QJsonObject{{"str", 13}, {"dex", 16}}}, {"styles", QJsonArray{"Archery"}}};
        d = Character::derive(c);
        QCOMPARE(d.value("ac").toInt(), 18);
        QVERIFY(d.value("warnings").toArray().contains("armor-strength:15"));
        QCOMPARE(d.value("attacks").toArray()[0].toObject().value("bonus").toString(), QString("+7"));
        c["className"] = "Wizard";
        d = Character::derive(c);
        QCOMPARE(d.value("attacks").toArray()[0].toObject().value("bonus").toString(), QString("+5"));
        QVERIFY(!d.value("attacks").toArray()[0].toObject().value("proficient").toBool());
        QVERIFY(d.value("warnings").toArray().contains("armor-untrained"));
    }

    void fightingStylesFollowClassAndRules() {
        const auto options = [](const char *cls, const char *rules, int level, const char *sub = "") {
            const QJsonObject c{{"className", cls}, {"rules", rules}, {"level", level}, {"sheetLevel", level},
                                {"subclass", QJsonObject{{"name", sub}}}};
            QStringList names;
            for (const QJsonValue &v : Character::styleOptions(c))
                names << v.toString();
            return std::make_pair(names, Character::styleCount(c));
        };
        auto [fighter14, one] = options("Fighter", "2014", 1);
        QCOMPARE(one, 1);
        QVERIFY(fighter14.contains("Superior Technique") && fighter14.contains("Unarmed Fighting"));
        QVERIFY(!fighter14.contains("Blessed Warrior"));
        auto [fighter24, n24] = options("Fighter", "2024", 1);
        QVERIFY(!fighter24.contains("Superior Technique"));
        QCOMPARE(fighter24.size(), 10);
        // Paladins and rangers from level 2, each with its own extra.
        QCOMPARE(options("Paladin", "2024", 1).second, 0);
        auto [paladin, p2] = options("Paladin", "2014", 2);
        QCOMPARE(p2, 1);
        QVERIFY(paladin.contains("Blessed Warrior") && !paladin.contains("Archery"));
        QVERIFY(options("Ranger", "2024", 2).first.contains("Druidic Warrior"));
        // The Champion's second: level 7 in 2024, 10 in 2014.
        QCOMPARE(options("Fighter", "2024", 7, "Champion").second, 2);
        QCOMPARE(options("Fighter", "2014", 7, "Champion").second, 1);
        QCOMPARE(options("Fighter", "2014", 10, "Champion").second, 2);
        QCOMPARE(options("Wizard", "2024", 5).second, 0);
        QVERIFY(options("Wizard", "2024", 5).first.isEmpty());
        Q_UNUSED(n24);
    }

    void fightingStylesOnASheet() {
        const auto section = [](const char *title, const QStringList &names) {
            QJsonArray features;
            for (const QString &n : names)
                features.append(QJsonObject{{"name", n}});
            return QJsonObject{{"title", title}, {"features", features}};
        };
        const QJsonArray sections{
            section("Fighter Features", {"Fighting Style", "Second Wind", "Fighting Style: Defense"}),
            section("Monk Features", {"Unarmored Defense"}),
            section("Feats", {"Archery", "Tough", "Fighting Style (great weapon fighting)"})};
        QCOMPARE(Character::stylesOnSheet(sections), (QStringList{"Defense", "Archery", "Great Weapon Fighting"}));
        QVERIFY(Character::stylesOnSheet(QJsonArray{section("Feats", {"Defensive Duelist"})}).isEmpty());
    }

    void fightingStylesCountInAttacks() {
        QJsonObject c{{"className", "Fighter"}, {"rules", "2024"}, {"level", 3}, {"sheetLevel", 3}, {"pdf", "/x.pdf"},
                      {"build", QJsonObject{{"abilities", QJsonObject{{"str", 16}, {"dex", 18}}},
                                            {"sheetStyles", QJsonArray{"Archery"}}}},
                      {"equipment", QJsonObject{{"weapons", QJsonArray{QJsonObject{{"name", "Pistol"}},
                                                                       QJsonObject{{"name", "Greatsword"}},
                                                                       QJsonObject{{"name", "Shortsword"}}}}}}};
        QJsonObject d = Character::derive(c);
        QJsonArray attacks = d.value("attacks").toArray();
        // Gunnar's case: Dexterity 4, proficiency 2, Archery 2.
        QCOMPARE(attacks[0].toObject().value("bonus").toString(), QString("+8"));
        QCOMPARE(d.value("styles").toArray().at(0).toObject().value("sheet").toBool(), true);
        QVERIFY(d.value("styles").toArray().at(0).toObject().value("text").toString().contains("ranged"));
        QVERIFY(!d.value("warnings").toArray().contains("style-choose"));   // the sheet says

        // Chosen in the app, alongside: both count, the sheet's listed once.
        QJsonObject build = c.value("build").toObject();
        build["styles"] = QJsonArray{"Archery", "Great Weapon Fighting", "Two-Weapon Fighting", "Nonsense"};
        c["build"] = build;
        d = Character::derive(c);
        QCOMPARE(d.value("styles").toArray().size(), 3);
        attacks = d.value("attacks").toArray();
        QCOMPARE(attacks[0].toObject().value("bonus").toString(), QString("+8"));
        QVERIFY(attacks[1].toObject().value("notes").toString().contains("Great Weapon Fighting"));
        QVERIFY(attacks[2].toObject().value("notes").toString().contains("Two-Weapon Fighting"));
        QVERIFY(!attacks[0].toObject().value("notes").toString().contains("Great Weapon"));
        c["rules"] = "2014";
        QVERIFY(Character::derive(c).value("styles").toArray()[1].toObject().value("text").toString().contains("reroll"));

        // Unarmed Fighting: a d8 with empty hands, a d6 holding something.
        c["rules"] = "2024";
        c["build"] = QJsonObject{{"abilities", QJsonObject{{"str", 16}}}, {"styles", QJsonArray{"Unarmed Fighting"}}};
        c["equipment"] = QJsonObject{};
        QCOMPARE(Character::derive(c).value("attacks").toArray().last().toObject().value("damage").toString(),
                 QString("1d8+3 bludgeoning"));
        c["equipment"] = QJsonObject{{"weapons", QJsonArray{QJsonObject{{"name", "Dagger"}}}}};
        const QJsonObject punch = Character::derive(c).value("attacks").toArray().last().toObject();
        QCOMPARE(punch.value("damage").toString(), QString("1d6+3 bludgeoning"));
        QVERIFY(punch.value("notes").toString().contains("1d8"));

        // A fighter without a sheet still to choose one is told.
        c.remove("pdf");
        c["build"] = QJsonObject{{"abilities", QJsonObject{{"str", 16}}}};
        QVERIFY(Character::derive(c).value("warnings").toArray().contains("style-choose"));
    }

    void sheetStylesAreKeptWhenTheSheetIsRead() {
        Table table;
        const QString pdf = table.dir.filePath("archer.pdf");
        QVERIFY(write(pdf, "%PDF"));
        QByteArray store = kStore;
        store.replace("/sheets/hollis.pdf", pdf.toUtf8());
        QVERIFY(write(table.store(), store));
        Backend backend(table.store(), table.helper());
        backend.selectId("hollis");
        backend.loadTraits();
        QTRY_COMPARE(table.character("hollis").value("build").toObject().value("sheetStyles").toArray(), QJsonArray{"Archery"});
        QCOMPARE(table.character("hollis").value("custom").toString(), QString("keep"));
        // The plugin's numbers have it too.
        QCOMPARE(backend.character().value("build").toMap().value("sheetStyles").toStringList(), QStringList{"Archery"});
        // A sheet without one, later: it goes.
        const QString plain = table.dir.filePath("plain.pdf");
        QVERIFY(write(plain, "%PDF"));
        store = kStore;
        store.replace("/sheets/hollis.pdf", plain.toUtf8());
        QVERIFY(write(table.store() + ".new", store));
        QVERIFY(QFile::remove(table.store()));
        QVERIFY(QFile::rename(table.store() + ".new", table.store()));
        QTRY_COMPARE(backend.character().value("pdf").toString(), plain);
        backend.loadTraits();
        QTRY_COMPARE(backend.traits().size(), 2);
        QTest::qWait(100);
        QVERIFY(!table.character("hollis").value("build").toObject().contains("sheetStyles"));
    }

    void builderAsksAFighterForAStyle() {
        Table table;
        Backend backend(table.store(), table.helper());
        Builder builder(&backend);
        builder.start();
        builder.set("name", "Ysolde Marr");
        builder.set("className", "Wizard");
        QVERIFY(!builder.steps().contains("style"));
        builder.set("className", "Fighter");
        QVERIFY(builder.steps().contains("style"));
        QCOMPARE(builder.styleChoices().size(), 10);
        builder.set("species", "Human");
        builder.set("background", "Soldier");
        builder.changeBonus("str", 1);
        builder.changeBonus("str", 1);
        builder.changeBonus("con", 1);
        builder.toggleSkill("perception");
        builder.toggleSkill("survival");
        builder.toggleSkill("acrobatics");
        for (int i = 0; i < 10 && builder.stepName() != "style"; ++i)
            builder.next();
        QCOMPARE(builder.stepName(), QString("style"));
        QVERIFY(!builder.canGoOn());
        builder.set("style", "Blessed Warrior");   // a paladin's
        QVERIFY(!builder.canGoOn());
        builder.set("style", "Defense");
        QVERIFY(builder.canGoOn());
        const QString id = builder.create();
        QCOMPARE(table.character(id).value("build").toObject().value("styles").toArray(), QJsonArray{"Defense"});
        // Chain mail 16, and Defense 1.
        QCOMPARE(backend.derived().value("ac").toInt(), 17);
    }

    void builderMakesAMulticlassCharacter() {
        Table table;
        QVERIFY(write(table.dir.filePath("plan.json"), QByteArray(kFighterPlan)
                    .replace("\"reminders\": [{\"kind\": \"asi\", \"level\": 4}]", "\"reminders\": []")
                    .replace("\"subclassLevel\": 3", "\"subclassLevel\": 0")));
        Backend backend(table.store(), table.helper());
        Builder builder(&backend);
        builder.start();
        builder.set("name", "Ysolde Marr");
        builder.set("className", "Fighter");
        builder.set("startLevel", 25);   // held to 20
        QCOMPARE(builder.draft().value("startLevel").toInt(), 20);
        builder.set("startLevel", 3);
        builder.set("milestone", false);
        builder.set("species", "Human");
        builder.set("background", "Soldier");
        builder.changeBonus("str", 1);
        builder.changeBonus("str", 1);
        builder.changeBonus("con", 1);
        builder.toggleSkill("perception");
        builder.toggleSkill("survival");
        builder.toggleSkill("acrobatics");
        for (int i = 0; i < 12 && builder.stepName() != "style"; ++i)
            builder.next();
        builder.set("style", "Defense");
        const QString id = builder.create();
        QVERIFY(!id.isEmpty());
        // Made at level 1 with the XP of level 3, and straight into level 2.
        QCOMPARE(table.character(id).value("xp").toInt(), 900);
        QVERIFY(backend.leveling());
        QCOMPARE(backend.buildingTo(), 3);
        QCOMPARE(backend.targetLevel(), 2);
        QTRY_COMPARE(backend.steps(), QStringList({"class", "hp", "mastery", "review"}));
        backend.next();
        backend.chooseHp("average");
        backend.next();
        backend.next();
        backend.next();
        // Level 3 follows by itself, and goes to a new class.
        QTRY_COMPARE(backend.targetLevel(), 3);
        QTRY_VERIFY(backend.leveling());
        QTRY_VERIFY(backend.steps().size() > 1);
        backend.chooseLevelClass("Wizard");
        QTRY_VERIFY(backend.levelClass() == "Wizard" && backend.steps().size() > 1 && backend.loading().isEmpty());
        backend.next();
        backend.chooseHp("average");
        while (backend.stepName() != "review" && backend.canGoOn())
            backend.next();
        backend.next();
        QTRY_VERIFY(!backend.leveling());
        const QJsonObject made = table.character(id);
        QCOMPARE(made.value("sheetLevel").toInt(), 3);
        QCOMPARE(Character::classText(made), QString("Fighter 2 / Wizard 1"));
        QCOMPARE(backend.buildingTo(), 0);
        QCOMPARE(backend.targetLevel(), 0);   // nothing more waiting
    }

    void windowBuilderStartingLevelKeys() {
        Window w;
        QVERIFY(w.window && QTest::qWaitForWindowExposed(w.window));
        w.window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        QTest::keyClick(w.window, Qt::Key_N);
        QTRY_VERIFY(w.builder.active());
        // Typing in the name, + is a letter of it; after Enter, a level.
        QTRY_VERIFY(w.window->activeFocusItem() && w.window->activeFocusItem()->objectName() == "builderName");
        for (const QChar ch : QStringLiteral("Ysolde+"))
            QTest::keyClick(w.window, ch.toLatin1());
        QCOMPARE(w.builder.draft().value("startLevel").toInt(), 1);
        QTest::keyClick(w.window, Qt::Key_Return);
        QTest::keyClick(w.window, Qt::Key_Plus);
        QTest::keyClick(w.window, Qt::Key_Plus);
        QTest::keyClick(w.window, Qt::Key_Minus);
        QCOMPARE(w.builder.draft().value("startLevel").toInt(), 2);
        QCOMPARE(w.builder.draft().value("name").toString(), QString("Ysolde+"));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    void classesFollowTheTotalLevel() {
        QJsonObject c{{"className", "Fighter"}, {"rules", "2014"}, {"level", 5}, {"sheetLevel", 5},
                      {"subclass", QJsonObject{{"name", "Eldritch Knight"}}},
                      {"build", QJsonObject{{"classes", QJsonArray{
                          QJsonObject{{"name", "Fighter"}, {"level", 3}},
                          QJsonObject{{"name", "Wizard"}, {"level", 2}},
                          QJsonObject{{"name", "Wizard"}, {"level", 4}},         // twice: dropped
                          QJsonObject{{"name", "Nonsense"}, {"level", 1}}}}}}};  // unknown: dropped
        QJsonArray list = Character::classesOf(c);
        QCOMPARE(list.size(), 2);
        QCOMPARE(list[0].toObject().value("subclass").toObject().value("name").toString(), QString("Eldritch Knight"));
        QCOMPARE(Character::classText(c), QString("Fighter 3 / Wizard 2"));
        // The plugin's quick level-up raised only the total: the first class takes it.
        c["sheetLevel"] = 6;
        QCOMPARE(Character::classText(c), QString("Fighter 4 / Wizard 2"));
        // A lower total comes off the first class, then the last ones.
        c["sheetLevel"] = 2;
        QCOMPARE(Character::classText(c), QString("Fighter 1 / Wizard 1"));
        // One class is a list of one.
        c["build"] = QJsonObject{};
        c["sheetLevel"] = 4;
        QCOMPARE(Character::classesOf(c).size(), 1);
        QCOMPARE(Character::classText(c), QString("Fighter"));
        QVERIFY(!Character::multiclassed(c));
    }

    void multiclassNumbers() {
        // Fighter 3 (Eldritch Knight) / Wizard 2: proficiency from 5, a Fighter's
        // saves and armor, a d10 for each fighter level and a d6 for each wizard one.
        QJsonObject c{{"className", "Fighter"}, {"rules", "2014"}, {"level", 5}, {"sheetLevel", 5},
                      {"subclass", QJsonObject{{"name", "Eldritch Knight"}}},
                      {"build", QJsonObject{{"abilities", QJsonObject{{"str", 16}, {"dex", 12}, {"int", 14}}},
                                            {"classes", QJsonArray{QJsonObject{{"name", "Fighter"}, {"level", 3}},
                                                                   QJsonObject{{"name", "Wizard"}, {"level", 2}}}}}},
                      {"equipment", QJsonObject{{"armor", QJsonObject{{"name", "Plate Armor"}}}}},
                      {"extras", QJsonObject{{"table", QJsonObject{{"hitDiceUsed", 1}}}}}};
        QJsonObject d = Character::derive(c);
        QCOMPARE(d.value("prof").toInt(), 3);
        QCOMPARE(d.value("classLevel").toString(), QString("Fighter 3 / Wizard 2"));
        QCOMPARE(d.value("hitDiceTotal").toString(), QString("3d10 + 2d6"));
        QCOMPARE(d.value("hitDiceLeft").toInt(), 4);
        QCOMPARE(d.value("hitDiceList").toArray(), (QJsonArray{10, 10, 6, 6}));   // a d10 was spent
        QVERIFY(!d.value("warnings").toArray().contains("armor-untrained"));
        QCOMPARE(d.value("saves").toObject().value("str").toObject().value("prof").toDouble(), 1.0);
        QCOMPARE(d.value("saves").toObject().value("int").toObject().value("prof").toDouble(), 0.0);
        // Caster level 1 (a third of 3) + 2 = 3: four 1st-level slots, two 2nd.
        QJsonArray slotRows = d.value("spellSlots").toObject().value("slots").toArray();
        QCOMPARE(slotRows.size(), 2);
        QCOMPARE(slotRows[0].toObject().value("max").toInt(), 4);
        QCOMPARE(slotRows[1].toObject().value("max").toInt(), 2);
        // Both cast with Intelligence; Second Wind and Action Surge at fighter level 3.
        QCOMPARE(d.value("castings").toArray().size(), 2);
        QStringList names;
        for (const QJsonValue &r : d.value("resources").toArray())
            names << r.toObject().value("name").toString();
        QVERIFY(names.contains("Second Wind") && names.contains("Action Surge"));
        QCOMPARE(d.value("styleCount").toInt(), 1);

        // Wizard first, then Fighter: only what multiclassing into Fighter
        // brings, so no heavy armor, and the wizard's saves.
        c["className"] = "Wizard";
        c.remove("subclass");
        c["build"] = QJsonObject{{"abilities", QJsonObject{{"str", 16}, {"int", 14}}},
                                 {"classes", QJsonArray{QJsonObject{{"name", "Wizard"}, {"level", 4}},
                                                        QJsonObject{{"name", "Fighter"}, {"level", 1}}}}};
        d = Character::derive(c);
        QVERIFY(d.value("warnings").toArray().contains("armor-untrained"));
        QCOMPARE(d.value("saves").toObject().value("int").toObject().value("prof").toDouble(), 1.0);
        c["equipment"] = QJsonObject{{"armor", QJsonObject{{"name", "Chain Shirt"}}},
                                     {"weapons", QJsonArray{QJsonObject{{"name", "Longsword"}}}}};
        d = Character::derive(c);
        QVERIFY(!d.value("warnings").toArray().contains("armor-untrained"));
        QVERIFY(d.value("attacks").toArray()[0].toObject().value("proficient").toBool());

        // Paladin 2 / Sorcerer 3: caster level 1 + 3 = 4, so three 2nd-level slots.
        // A warlock's pact slots stay apart, at the warlock's own level.
        c["className"] = "Paladin";
        c["build"] = QJsonObject{{"classes", QJsonArray{QJsonObject{{"name", "Paladin"}, {"level", 2}},
                                                        QJsonObject{{"name", "Sorcerer"}, {"level", 3}},
                                                        QJsonObject{{"name", "Warlock"}, {"level", 2}}}}};
        c["sheetLevel"] = 7;
        c["level"] = 7;
        const QJsonObject spells = Character::spellSlots(c);
        QCOMPARE(spells.value("slots").toArray()[1].toObject().value("max").toInt(), 3);
        QCOMPARE(spells.value("pact").toObject().value("max").toInt(), 2);
        QCOMPARE(spells.value("pact").toObject().value("level").toInt(), 1);
        QVERIFY(spells.value("prepares").toBool());
        QCOMPARE(Character::derive(c).value("styleCount").toInt(), 1);

        // Multiclassing into a class needs 13 in its abilities.
        QCOMPARE(Character::missingForClass("Paladin", {{"str", 13}, {"cha", 12}}), QStringList{"cha"});
        QVERIFY(Character::missingForClass("Fighter", {{"str", 8}, {"dex", 13}}).isEmpty());
        QCOMPARE(Character::missingForClass("Fighter", {{"str", 8}, {"dex", 8}}), (QStringList{"str", "dex"}));
    }

    void gunslingerFirearmsAttack() {
        // A 2014 fighter with the Gunslinger's guns, and the Pistol, which the
        // 2014 Dungeon Master's Guide has too.
        const QJsonObject c{{"className", "Fighter"}, {"rules", "2014"}, {"level", 3}, {"sheetLevel", 3},
                            {"build", QJsonObject{{"abilities", QJsonObject{{"str", 10}, {"dex", 16}}}}},
                            {"equipment", QJsonObject{{"weapons", QJsonArray{
                                QJsonObject{{"name", "Palm Pistol"}}, QJsonObject{{"name", "Hand Mortar"}},
                                QJsonObject{{"name", "Pistol"}}}}}}};
        const QJsonArray attacks = Character::derive(c).value("attacks").toArray();
        QCOMPARE(attacks.size(), 4);
        const QJsonObject palm = attacks[0].toObject();
        QCOMPARE(palm.value("bonus").toString(), QString("+5"));
        QCOMPARE(palm.value("damage").toString(), QString("1d8+3 piercing"));
        QCOMPARE(palm.value("ability").toString(), QString("dex"));
        QVERIFY(palm.value("notes").toString().contains("Misfire 1"));
        QVERIFY(palm.value("notes").toString().contains("Firearm"));
        QCOMPARE(attacks[1].toObject().value("damage").toString(), QString("2d8+3 fire"));
        QCOMPARE(attacks[2].toObject().value("damage").toString(), QString("1d10+3 piercing"));
    }

    void gunsCarryTheirLoad() {
        // A Giff with a Pistol (Loading), a Shotgun (Reload 2 shots), an
        // Automatic Rifle (burst fire), a Gunslinger's Pepperbox (Misfire)
        // and a longbow. Firearms Mastery takes away Loading, not Reload.
        QJsonObject c{{"className", "Fighter"}, {"rules", "2024"}, {"level", 3},
                      {"stats", QJsonObject{{"ignoresLoading", true}}},
                      {"equipment", QJsonObject{{"weapons", QJsonArray{
                          QJsonObject{{"name", "Pistol"}}, QJsonObject{{"name", "Shotgun"}},
                          QJsonObject{{"name", "Automatic Rifle"}}, QJsonObject{{"name", "Pepperbox"}},
                          QJsonObject{{"name", "Longbow"}}, QJsonObject{{"name", "Light Crossbow"}}}}}}};
        QJsonArray attacks = Character::derive(c).value("attacks").toArray();
        const QJsonObject pistol = attacks[0].toObject(), shotgun = attacks[1].toObject(), rifle = attacks[2].toObject(),
                          pepperbox = attacks[3].toObject(), bow = attacks[4].toObject(), crossbow = attacks[5].toObject();
        QVERIFY2(pistol.value("notes").toString().contains("Loading ignored"), qPrintable(pistol.value("notes").toString()));
        QVERIFY(!pistol.contains("shots"));
        QCOMPARE(pistol.value("ammo").toString(), QString("bullets"));
        QCOMPARE(shotgun.value("shots").toInt(), 2);
        QCOMPARE(rifle.value("shots").toInt(), 30);
        QVERIFY(rifle.value("burst").toBool());
        QCOMPARE(pepperbox.value("shots").toInt(), 6);
        QCOMPARE(pepperbox.value("misfire").toInt(), 2);
        QCOMPARE(bow.value("ammo").toString(), QString("arrows"));
        QCOMPARE(crossbow.value("ammo").toString(), QString("bolts"));
        // Not a Giff: the crossbow keeps Loading, and so would a pistol.
        QVERIFY(crossbow.value("notes").toString().contains("Loading"));
        c["stats"] = QJsonObject{};
        attacks = Character::derive(c).value("attacks").toArray();
        QVERIFY(!attacks[0].toObject().value("notes").toString().contains("ignored"));
        // The plugin gets the load with each weapon.
        const QJsonArray plugin = Character::forPlugin(Character::derive(c)).value("weapons").toArray();
        QCOMPARE(plugin[1].toObject().value("shots").toInt(), 2);
        QVERIFY(plugin[2].toObject().value("burst").toBool());
        QCOMPARE(plugin[3].toObject().value("misfire").toInt(), 2);
        QCOMPARE(plugin[4].toObject().value("ammo").toString(), QString("arrows"));
    }

    void ammunitionIsCountedOnlyWhenAsked() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.selectId("hollis");
        backend.addEquipment({{"kind", "weapon"}, {"name", "Shotgun"}});
        QVERIFY(!table.character("hollis").value("equipment").toObject().contains("countAmmo"));
        backend.setCountAmmo(true);
        QVERIFY(table.character("hollis").value("equipment").toObject().value("countAmmo").toBool());
        // Where the bar plugin counts it, and never past what it takes.
        backend.setAmmo("bullets", 20000);
        backend.setAmmo("<b>", 5);
        const QJsonObject ammo = table.character("hollis").value("extras").toObject().value("table").toObject().value("ammo").toObject();
        QCOMPARE(ammo.keys(), QStringList{"bullets"});
        QCOMPARE(ammo.value("bullets").toInt(), 9999);
        backend.setAmmo("bullets", -4);
        QCOMPARE(table.character("hollis").value("extras").toObject().value("table").toObject().value("ammo").toObject()
                     .value("bullets").toInt(), 0);
        // Off again: the switch goes, what was counted stays for next time.
        backend.setCountAmmo(false);
        QVERIFY(!table.character("hollis").value("equipment").toObject().contains("countAmmo"));
        QVERIFY(table.character("hollis").value("extras").toObject().value("table").toObject().contains("ammo"));
    }

    void everyWeaponHasAnAttackWithItsMastery() {
        // A 2024 gunslinger as D&D Beyond exports one: masteries named under
        // Weapon Mastery, an unarmed strike and a magic weapon in the weapon
        // rows, and a Pistol and a Shotgun carried in the app. Carried and
        // sheet weapons have attacks; mastered ones left at home don't.
        QJsonObject c{{"className", "Fighter"}, {"rules", "2024"}, {"level", 3}, {"sheetLevel", 3}, {"pdf", "/x.pdf"},
                      {"stats", QJsonObject{
                          {"abilities", QJsonObject{{"str", QJsonObject{{"score", 10}}}, {"dex", QJsonObject{{"score", 16}}}}},
                          {"weapons", QJsonArray{
                              QJsonObject{{"name", "Unarmed Strike"}, {"atk", 2}, {"damage", "1 Bludgeoning"}},
                              QJsonObject{{"name", "Flame Pistol +1"}, {"atk", 7}, {"damage", "2d6+4 Fire"}, {"notes", "Homebrew"}}}},
                          {"masteries", QJsonArray{
                              QJsonObject{{"weapon", "Automatic Rifle"}, {"mastery", "Slow"}},
                              QJsonObject{{"weapon", "Shotgun"}, {"mastery", "Push"}},
                              QJsonObject{{"weapon", "Moon Lance"}, {"mastery", "Topple"}}}}}},
                      {"equipment", QJsonObject{{"weapons", QJsonArray{QJsonObject{{"name", "Pistol"}},
                                                                       QJsonObject{{"name", "Shotgun"}}}}}}};
        QJsonObject d = Character::derive(c);
        QJsonArray attacks = d.value("attacks").toArray();
        QStringList names;
        for (const QJsonValue &v : attacks)
            names << v.toObject().value("name").toString();
        QCOMPARE(names, (QStringList{"Pistol", "Shotgun", "Flame Pistol +1", "Unarmed Strike"}));
        // The Pistol isn't mastered, so it shows no mastery though it has one.
        QVERIFY(!attacks[0].toObject().contains("mastery"));
        const QJsonObject push = attacks[1].toObject();
        QCOMPARE(push.value("mastery").toString(), QString("Push"));
        QCOMPARE(push.value("bonus").toString(), QString("+5"));
        QCOMPARE(push.value("damage").toString(), QString("2d8+3 piercing"));
        QCOMPARE(push.value("mod").toInt(), 3);
        QVERIFY(push.value("notes").toString().startsWith("Mastery: Push"));
        const QJsonObject sheetOnly = attacks[2].toObject();
        QCOMPARE(sheetOnly.value("bonus").toString(), QString("+7"));
        QCOMPARE(sheetOnly.value("notes").toString(), QString("Homebrew"));
        // The rest are listed, to be carried.
        const QJsonArray home = d.value("masteredNotCarried").toArray();
        QCOMPARE(home.size(), 2);
        QCOMPARE(home[0].toObject().value("name").toString(), QString("Automatic Rifle"));
        QVERIFY(home[0].toObject().value("known").toBool());
        QVERIFY(!home[1].toObject().value("known").toBool());

        // The plugin gets the attacks, with their masteries.
        const QJsonArray plugin = Character::forPlugin(d).value("weapons").toArray();
        QCOMPARE(plugin.size(), 4);
        QCOMPARE(plugin[1].toObject().value("mastery").toString(), QString("Push"));

        // A weapon taken out in the app stays off, though the sheet has it.
        QJsonObject equipment = c.value("equipment").toObject();
        equipment["dropped"] = QJsonArray{"flame pistol +1"};
        c["equipment"] = equipment;
        names.clear();
        for (const QJsonValue &v : Character::derive(c).value("attacks").toArray())
            names << v.toObject().value("name").toString();
        QVERIFY(!names.contains("Flame Pistol +1"));

        // A Giff's Hippo Build, read from the sheet, doubles what's carried.
        const int capacity = Character::derive(c).value("capacity").toInt();
        QJsonObject stats = c.value("stats").toObject();
        stats["carryLarger"] = true;
        c["stats"] = stats;
        QCOMPARE(Character::derive(c).value("capacity").toInt(), capacity * 2);

        // Under the 2014 rules there are no masteries.
        c["rules"] = "2014";
        d = Character::derive(c);
        QVERIFY(!d.value("attacks").toArray()[1].toObject().contains("mastery"));
        QVERIFY(d.value("masteredNotCarried").toArray().isEmpty());
    }

    void unarmoredDefenseAndMagicItems() {
        QJsonObject barbarian{{"className", "Barbarian"}, {"level", 1},
                              {"build", QJsonObject{{"abilities", QJsonObject{{"dex", 14}, {"con", 16}, {"wis", 14}}}}}};
        QCOMPARE(Character::derive(barbarian).value("ac").toInt(), 15);
        barbarian["equipment"] = QJsonObject{{"shield", QJsonObject{{"magic", 1}}}};
        QCOMPARE(Character::derive(barbarian).value("ac").toInt(), 18);
        QJsonObject monk = barbarian;
        monk["className"] = "Monk";
        QCOMPARE(Character::derive(monk).value("ac").toInt(), 10 + 2 + 3);  // the shield ends Unarmored Defense

        // A cloak counts once attuned; an amulet sets Constitution to 19.
        QJsonObject c{{"className", "Rogue"}, {"level", 5},
                      {"stats", QJsonObject{{"abilities", QJsonObject{{"dex", QJsonObject{{"score", 18}}},
                                                                      {"con", QJsonObject{{"score", 12}}}}}}},
                      {"equipment", QJsonObject{{"magic", QJsonArray{
                                                     QJsonObject{{"name", "Cloak of Protection"}, {"attuned", false}},
                                                     QJsonObject{{"name", "Amulet of Health"}, {"attuned", true}}}}}}};
        QJsonObject d = Character::derive(c);
        QCOMPARE(d.value("ac").toInt(), 14);
        QCOMPARE(d.value("abilities").toObject().value("con").toObject().value("score").toInt(), 19);
        QCOMPARE(d.value("attuned").toArray().size(), 1);
        QJsonArray magic = c.value("equipment").toObject().value("magic").toArray();
        magic[0] = QJsonObject{{"name", "Cloak of Protection"}, {"attuned", true}};
        c["equipment"] = QJsonObject{{"magic", magic}};
        d = Character::derive(c);
        QCOMPARE(d.value("ac").toInt(), 15);
        // Dexterity's save: +4, proficient as a rogue (+3), and the cloak's +1.
        QCOMPARE(d.value("saves").toObject().value("dex").toObject().value("value").toInt(), 8);
    }

    void equipmentIsSavedAndKeepsTheRest() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.selectId("tove");
        backend.addEquipment({{"kind", "weapon"}, {"name", "Rapier"}});
        backend.addEquipment({{"kind", "weapon"}, {"name", "Lightsaber"}});  // not a weapon in the rules
        backend.addEquipment({{"kind", "armor"}, {"name", "Studded Leather Armor"}});
        backend.addEquipment({{"kind", "gear"}, {"name", "Rope, hempen (50 feet)"}});
        backend.addEquipment({{"kind", "gear"}, {"name", "Rope, hempen (50 feet)"}, {"qty", 2}});
        backend.addEquipment({{"kind", "gear"}, {"name", "Lucky <b>coin</b>"}, {"weight", 0}});
        backend.addEquipment({{"kind", "weapon"}, {"name", "Pepperbox"},
                              {"custom", QVariantMap{{"damage", "1d10"}, {"type", "piercing"}, {"ranged", true},
                                                     {"properties", QVariantList{"firearm", "loading"}}}}});
        for (const char *item : {"Cloak of Protection", "Ring of Protection", "Bracers of Defense", "Amulet of Health"})
            backend.addEquipment({{"kind", "magic"}, {"name", item}});
        for (int i = 0; i < 4; ++i)
            backend.changeEquipment("magic", i, "attune");
        QCOMPARE(backend.error(), QString("attunement-full"));
        backend.changeEquipment("weapon", 0, "magic", 2);
        backend.setCoin("gp", 75);

        const QJsonObject tove = table.character("tove");
        const QJsonObject e = tove.value("equipment").toObject();
        QCOMPARE(e.value("weapons").toArray().size(), 2);
        QCOMPARE(e.value("weapons").toArray()[0].toObject().value("magic").toInt(), 2);
        QCOMPARE(e.value("armor").toObject().value("name").toString(), QString("Studded Leather Armor"));
        QCOMPARE(e.value("items").toArray()[0].toObject().value("qty").toInt(), 3);
        QCOMPARE(e.value("items").toArray()[1].toObject().value("name").toString(), QString("Lucky <b>coin</b>"));
        int attuned = 0;
        for (const QJsonValue &v : e.value("magic").toArray())
            attuned += v.toObject().value("attuned").toBool();
        QCOMPARE(attuned, 3);
        QCOMPARE(e.value("coins").toObject().value("gp").toInt(), 75);
        // Without a sheet, the plugin's numbers come from here: the rapier
        // with Dexterity, which a 2014 rogue is trained with.
        QCOMPARE(tove.value("stats").toObject().value("weapons").toArray()[0].toObject().value("name").toString(),
                 QString("Rapier +2"));
        QCOMPARE(backend.derived().value("attacks").toList().size(), 3);

        backend.changeEquipment("item", 0, "qty", -3);
        QCOMPARE(table.character("tove").value("equipment").toObject().value("items").toArray().size(), 1);
        backend.changeEquipment("weapon", 1, "proficient");
        QVERIFY(table.character("tove").value("equipment").toObject().value("weapons").toArray()[1].toObject().contains("proficient"));
        backend.changeEquipment("weapon", 1, "proficient");
        QVERIFY(!table.character("tove").value("equipment").toObject().value("weapons").toArray()[1].toObject().contains("proficient"));
        QCOMPARE(table.character("hollis").value("custom").toString(), QString("keep"));
    }

    void equipmentGoesOntoTheSheet() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.selectId("hollis");
        backend.addEquipment({{"kind", "weapon"}, {"name", "Pistol"}});
        // Hollis has a sheet, so the plugin's numbers wait for it.
        QVERIFY(!table.character("hollis").contains("stats"));
        // The sheet isn't on this machine.
        backend.writeEquipment();
        QCOMPARE(backend.error(), QString("not-found"));
        backend.clearError();

        const QString pdf = table.dir.filePath("hollis.pdf");
        QVERIFY(write(pdf, "%PDF"));
        QByteArray store = QByteArray(kStore).replace("/sheets/hollis.pdf", pdf.toUtf8());
        QVERIFY(write(table.store(), store));
        backend.addEquipment({{"kind", "weapon"}, {"name", "Pistol"}});
        backend.writeEquipment();
        QTRY_COMPARE(backend.notice().value("kind").toString(), QString("applied"));
        QVERIFY(table.calls().contains("apply " + pdf + " --values {"));
        QVERIFY(table.calls().contains("\"name\":\"Pistol\""));
        QCOMPARE(table.character("hollis").value("stats").toObject().value("ac").toInt(), 19);
    }

    void aFreshSheetBecomesTheSheetOfACharacterWithout() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.setSheetFolder(table.dir.filePath("Sheets"));
        backend.selectId("mira");
        QVERIFY(write(table.dir.filePath("Sheets/Mira.pdf"), "") || QDir().mkpath(table.dir.filePath("Sheets")));
        QVERIFY(write(table.dir.filePath("Sheets/Mira.pdf"), "taken"));
        backend.makeSheet();
        QTRY_COMPARE(backend.notice().value("kind").toString(), QString("sheet"));
        const QString made = table.dir.filePath("Sheets/Mira 2.pdf");
        QCOMPARE(backend.notice().value("path").toString(), made);
        QVERIFY(backend.notice().value("linked").toBool());
        // Saved by its place in the list's folder, so the folder can move.
        QCOMPARE(table.character("mira").value("pdf").toString(), QString("Sheets/Mira 2.pdf"));
        QCOMPARE(backend.character().value("pdf").toString(), made);
        QVERIFY(!table.calls().contains("--from"));
    }

    void guidesLinkToTheClass() {
        QCOMPARE(Backend::guideFor("Fighter", "2014"), QString("https://rpgbot.net/dnd5/characters/classes/fighter/"));
        QCOMPARE(Backend::guideFor("Wizard 5", "2024"), QString("https://rpgbot.net/2024-dnd/classes/wizard/"));
        QCOMPARE(Backend::guideFor("Gunslinger", "2024"), QString());
    }

    void wikiClassesBeyondTheBooks() {
        // Blood Hunter and the Mystic: 2014 only, with their names, rules
        // and resources, and no rpgbot guide.
        QCOMPARE(Character::classTitle("blood"), QString("Blood Hunter"));
        QCOMPARE(Character::classData("Blood Hunter 3").value("hitDie").toInt(), 10);
        QVERIFY(Character::classInRules("blood", "2014"));
        QVERIFY(!Character::classInRules("mystic", "2024"));
        QVERIFY(Character::classInRules("artificer", "2024"));
        QCOMPARE(Backend::guideFor("Blood Hunter", "2014"), QString());
        QHash<QString, int> scores{{"str", 8}, {"dex", 14}, {"int", 10}, {"wis", 13}};
        QCOMPARE(Character::missingForClass("Blood Hunter", scores), QStringList({"int"}));
        scores["dex"] = 8;
        scores["int"] = 13;
        QCOMPARE(Character::missingForClass("Blood Hunter", scores), QStringList({"str", "dex"}));

        auto resources = [](const QJsonObject &c) {
            QStringList out;
            for (const QJsonValue &v : Character::derive(c).value("resources").toArray())
                out << QStringLiteral("%1 %2 %3").arg(v.toObject().value("name").toString())
                           .arg(v.toObject().value("max").toInt()).arg(v.toObject().value("recharge").toString());
            return out;
        };
        QCOMPARE(resources(QJsonObject{{"className", "Blood Hunter"}, {"rules", "2014"}, {"sheetLevel", 6}}),
                 QStringList({"Blood Maledict 2 short"}));
        QCOMPARE(resources(QJsonObject{{"className", "Mystic"}, {"rules", "2014"}, {"sheetLevel", 5}}),
                 QStringList({"Psi Points 27 long"}));
        QCOMPARE(Character::derive(QJsonObject{{"className", "Blood Hunter"}, {"rules", "2014"}, {"sheetLevel", 4}})
                     .value("hitDie").toInt(), 10);

        Table table;
        Backend backend(table.store(), table.helper());
        Builder builder(&backend);
        builder.start();
        auto offered = [&] {
            QStringList out;
            for (const QVariant &v : builder.classes())
                out << v.toMap().value("name").toString();
            return out;
        };
        QVERIFY(!offered().contains("Blood Hunter"));
        QVERIFY(offered().contains("Artificer"));
        builder.set("className", "Mystic");  // not a 2024 class
        QCOMPARE(builder.draft().value("className").toString(), QString());
        builder.set("rules", "2014");
        QVERIFY(offered().contains("Blood Hunter"));
        QVERIFY(offered().contains("Mystic"));
        builder.set("className", "Blood Hunter");
        QCOMPARE(builder.draft().value("className").toString(), QString("Blood Hunter"));
        builder.set("rules", "2024");  // gone with the rules that have it
        QCOMPARE(builder.draft().value("className").toString(), QString());
    }

    void subclassesComeFromTheSheet() {
        auto feature = [](const QString &name, const QStringList &uses = {}) {
            return QJsonObject{{"name", name}, {"uses", QJsonArray::fromStringList(uses)}};
        };
        auto section = [](const QString &title, const QJsonArray &features) {
            return QJsonObject{{"title", title}, {"features", features}};
        };
        // A book's subclass is the choice in the feature it's picked with.
        const QJsonArray cleric{section("Cleric Features", {feature("Channel Divinity"), feature("Cleric Subclass", {"Light Domain"}),
                                                            feature("Light Domain Spells")}),
                                section("Giff Species Traits", {feature("Hippo Build")}), section("Feats", {feature("Tough")})};
        QCOMPARE(Character::subclassesOnSheet(cleric).value("cleric"), QString("Light Domain"));
        // Critical Role's Gunslinger has a section of its own after the class's.
        const QJsonArray gunslinger{section("Fighter Features", {feature("Action Surge"), feature("Fighter Subclass")}),
                                    section("Gunslinger (CR)", {feature("Adept Marksman")}),
                                    section("Giff Species Traits", {feature("Hippo Build")})};
        QCOMPARE(Character::subclassesOnSheet(gunslinger).value("fighter"), QString("Gunslinger"));
        // Several classes, and one whose subclass is yet to come.
        const QJsonArray several{section("Fighter Features", {feature("Martial Archetype", {"Champion"})}),
                                 section("Wizard Features", {feature("Arcane Recovery")}),
                                 section("Feats", {})};
        const auto found = Character::subclassesOnSheet(several);
        QCOMPARE(found.value("fighter"), QString("Champion"));
        QVERIFY(!found.contains("wizard"));
        // A pick with nothing chosen, followed by species traits, names nothing.
        const QJsonArray none{section("Rogue Features", {feature("Rogue Subclass")}), section("Elf Species Traits", {})};
        QVERIFY(Character::subclassesOnSheet(none).isEmpty());
    }

    void characterCardSaysWhoTheyAre() {
        Table table;
        Backend backend(table.store(), table.helper());
        QVariantMap c = backend.characterWithId("hollis");
        QVariantMap extras = c.value("extras").toMap();
        extras["app"] = QVariantMap{{"ac", 17}, {"initiative", 2}, {"passive", 13}, {"speed", "30 ft. (Walking)"},
                                    {"abilities", QVariantMap{{"str", QVariantMap{{"score", 16}, {"mod", 3}}},
                                                              {"dex", QVariantMap{{"score", 9}}}}},
                                    {"weapons", QVariantList{QVariantMap{{"name", "Longsword"}, {"atk", 5}, {"damage", "1d8+3 slashing"}}}}};
        extras["traits"] = QVariantList{QVariantMap{{"name", "Lucky charm"}}};
        extras["hiddenFeatures"] = QStringList{"Second Wind"};
        c["extras"] = extras;
        c["subclass"] = QVariantMap{{"name", "Champion"}};
        c["build"] = QVariantMap{{"species", "Dwarf"}, {"background", "Soldier"},
                                 {"features", QStringList{"Second Wind", "Action Surge", "Speed", "Action Surge"}}};
        c["pdf"] = "";
        const QVariantMap card = backend.cardData(c, {{"age", "61"}, {"weight", "180"}, {"hair", "Red"}});
        QCOMPARE(card.value("line").toString(), QString("Dwarf · Fighter 3 (Champion) · Soldier"));
        QStringList tiles;
        for (const QVariant &t : card.value("tiles").toList())
            tiles << t.toMap().value("label").toString() + "=" + t.toMap().value("value").toString();
        QCOMPARE(tiles, QStringList({"Armor Class=17", "Hit points=36", "Initiative=+2", "Speed=30 ft.",
                                     "Passive Perception=13", "Proficiency=+2"}));
        const QVariantList abilities = card.value("abilities").toList();
        QCOMPARE(abilities.size(), 2);
        QCOMPARE(abilities.at(1).toMap().value("mod").toString(), QString("-1"));   // 9 works out to -1
        QCOMPARE(card.value("attacks").toList().first().toMap().value("atk").toString(), QString("+5"));
        QCOMPARE(card.value("looks").toList().at(1).toMap().value("value").toString(), QString("180 lb."));
        // Hidden, bookkeeping and repeated features are left out.
        const QVariantList features = card.value("features").toList();
        QCOMPARE(features.size(), 2);
        QCOMPARE(features.at(0).toMap().value("names").toStringList(), QStringList({"Action Surge"}));
        QCOMPARE(features.at(1).toMap().value("names").toStringList(), QStringList({"Lucky charm"}));
        QVERIFY(card.value("picture").toString().isEmpty());

        // It draws on white, whatever it holds.
        QImage page(420, 594, QImage::Format_RGB32);
        page.fill(Qt::black);
        {
            QPainter painter(&page);
            Backend::paintCard(painter, QRectF(0, 0, 420, 594), 2.0, card);
        }
        QCOMPARE(page.pixelColor(2, 2), QColor(Qt::white));

        // Saved as a PDF beside the list, never over a file.
        backend.selectId("mira");
        backend.makeCard();
        QTRY_COMPARE(backend.notice().value("kind").toString(), QString("card"));
        const QString first = backend.notice().value("path").toString();
        QVERIFY(first.endsWith("/Mira card.pdf"));
        QFile pdf(first);
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        QVERIFY(pdf.read(5) == "%PDF-");
        backend.makeCard();
        QTRY_VERIFY(backend.notice().value("path").toString().endsWith("/Mira card 2.pdf"));
        QVERIFY(!QFileInfo::exists(first + ".part"));
    }

    void spellCardsComeFromTheWikiAndTheSheet() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.selectId("mira");
        backend.makeSpellCards({QVariantMap{{"name", "Mage Armor"}, {"level", 1}},
                                QVariantMap{{"name", "Nowhere"}, {"level", 2}, {"range", "Touch"}, {"notes", "Homebrew: glows."}},
                                QVariantMap{{"name", "Counterspell"}, {"level", 3}},
                                QVariantMap{{"name", "mage armor"}, {"level", 1}}});      // once is enough
        QTRY_COMPARE(backend.notice().value("kind").toString(), QString("spellcards"));
        QCOMPARE(backend.notice().value("spells").toInt(), 3);
        QCOMPARE(backend.notice().value("count").toInt(), 3);
        const QString path = backend.notice().value("path").toString();
        QVERIFY(path.endsWith("/Mira spell cards.pdf"));
        QFile pdf(path);
        QVERIFY(pdf.open(QIODevice::ReadOnly) && pdf.read(5) == "%PDF-");
        QVERIFY(!QFileInfo::exists(path + ".part"));

        // A long spell goes on over more cards; a short one keeps its size.
        QString longText;
        for (int i = 0; i < 400; ++i)
            longText += QStringLiteral("word%1 ").arg(i);
        const QVariantList cards = Backend::spellCardsFrom(
            {QVariantMap{{"name", "Wish"}, {"level", 9}, {"text", longText.trimmed()}},
             QVariantMap{{"name", "Shield"}, {"level", 1}, {"text", "An invisible barrier."}}}, 4.0);
        QVERIFY(cards.size() >= 3);
        QVERIFY(cards.first().toMap().value("first").toBool() && cards.first().toMap().value("more").toBool());
        QVERIFY(!cards.at(1).toMap().value("first").toBool());
        QStringList words;
        for (int i = 0; i < cards.size() - 1; ++i)
            words << cards.at(i).toMap().value("part").toString();
        QCOMPARE(words.join(' '), longText.trimmed());               // nothing lost between cards
        QCOMPARE(cards.last().toMap().value("size").toDouble(), 2.9);
        QImage page(254, 356, QImage::Format_RGB32);
        page.fill(Qt::black);
        {
            QPainter painter(&page);
            Backend::paintSpellCard(painter, QRectF(0, 0, 254, 356), 4.0, cards.first().toMap());
        }
        QCOMPARE(page.pixelColor(8, 200), QColor(Qt::white));   // the card, inside its edge
    }

    void sessionLogWritesWhatHappens() {
        Table table;
        Backend backend(table.store(), table.helper());
        SessionLog &log = *backend.sessionLog();
        qint64 clock = 1797400000000;
        log.setNow(clock);
        auto entries = [&] {
            QVariantList all;
            const QVariantList sessions = log.sessions();
            for (auto it = sessions.crbegin(); it != sessions.crend(); ++it)
                all += it->toMap().value("entries").toList();
            return all;
        };
        auto kinds = [&] {
            QStringList out;
            for (const QVariant &e : entries())
                out << e.toMap().value("kind").toString();
            return out;
        };
        QVERIFY(entries().isEmpty());                  // seeing them first says nothing

        // Hollis: 30 of 36. Damage, healing, temporary hit points, damage through them.
        QVERIFY(backend.changeHp("7"));
        QVERIFY(backend.changeHp("+3"));
        QVERIFY(backend.changeHp("t5"));
        QVERIFY(backend.changeHp("8"));
        QCOMPARE(kinds(), QStringList({"damage", "heal", "temp", "damage"}));
        QCOMPARE(entries().at(0).toMap().value("amount").toInt(), 7);
        QCOMPARE(entries().at(0).toMap().value("current").toInt(), 23);
        QCOMPARE(entries().at(1).toMap().value("amount").toInt(), 3);
        QCOMPARE(entries().at(3).toMap().value("amount").toInt(), 8);      // 5 temporary, then 3
        QCOMPARE(entries().at(3).toMap().value("name").toString(), QString("Hollis"));

        // Conditions on and off; a long rest says itself what it healed.
        backend.toggleCondition("Prone");
        backend.toggleCondition("Prone");
        backend.longRest();
        QCOMPARE(kinds().mid(4), QStringList({"condition", "condition", "rest"}));
        QVERIFY(entries().at(4).toMap().value("on").toBool());
        QCOMPARE(entries().at(6).toMap().value("healed").toInt(), 13);

        // XP for one who levels by it; and what the plugin writes, read later.
        backend.selectId("mira");
        QVERIFY(backend.giveXp("300"));
        QCOMPARE(kinds().last(), QString("xp"));
        QCOMPARE(entries().last().toMap().value("amount").toInt(), 300);
        QByteArray changed;
        {
            QFile f(table.store());
            QVERIFY(f.open(QIODevice::ReadOnly));
            changed = f.readAll();
        }
        QJsonObject root = QJsonDocument::fromJson(changed).object();
        QJsonArray list = root.value("characters").toArray();
        for (int i = 0; i < list.size(); ++i) {
            QJsonObject c = list.at(i).toObject();
            if (c.value("id").toString() == "hollis") {
                c["hp"] = QJsonObject{{"max", 36}, {"current", 26}, {"temp", 0}};
                list[i] = c;
            }
        }
        root["characters"] = list;
        QVERIFY(write(table.store() + ".new", QJsonDocument(root).toJson()));
        QVERIFY(QFile::remove(table.store()));
        QVERIFY(QFile::rename(table.store() + ".new", table.store()));
        QTRY_COMPARE(kinds().last(), QString("damage"));
        QCOMPARE(entries().last().toMap().value("amount").toInt(), 10);

        // A note; a new session after eight hours; titles; removing a line.
        QVERIFY(log.note("Met the smuggler Varo at the docks."));
        QVERIFY(!log.note("   "));
        QCOMPARE(log.sessions().size(), 1);
        clock += 9LL * 60 * 60 * 1000;
        log.setNow(clock);
        QVERIFY(log.note("Back on the road."));
        QCOMPARE(log.sessions().size(), 2);
        const QVariantMap newest = log.sessions().first().toMap();
        QCOMPARE(newest.value("number").toInt(), 2);
        log.setTitle(newest.value("start").toString(), "  The road north ");
        QCOMPARE(log.sessions().first().toMap().value("title").toString(), QString("The road north"));
        log.startSession();
        QCOMPARE(log.sessions().size(), 3);
        QCOMPARE(log.sessions().first().toMap().value("entries").toList().size(), 0);
        int varo = 0;
        for (const QVariant &e : entries())
            if (e.toMap().value("text").toString().startsWith("Met the smuggler"))
                varo = e.toMap().value("n").toInt();
        QVERIFY(varo > 0);
        log.remove(varo);
        for (const QVariant &e : entries())
            QVERIFY(!e.toMap().value("text").toString().startsWith("Met the smuggler"));
        QVERIFY(log.canRestore());
        const int count = entries().size();
        log.restore();
        QCOMPARE(entries().size(), count + 1);
        QVERIFY(!log.canRestore());
        log.remove(varo);

        // Kept: a new window finds it all.
        Backend again(table.store(), table.helper());
        QCOMPARE(again.sessionLog()->sessions().size(), 3);
        QCOMPARE(again.sessionLog()->sessions().at(1).toMap().value("title").toString(), QString("The road north"));
        QVERIFY(QFileInfo::exists(QFileInfo(table.store()).absolutePath() + "/session-log.json"));
    }

    void sessionLogPageFromTheKeyboard() {
        Window w;
        QVERIFY(QTest::qWaitForWindowExposed(w.window));
        SessionLog &log = *w.backend.sessionLog();
        QVERIFY(log.note("One."));
        QVERIFY(log.note("Two."));
        QTest::keyClick(w.window, Qt::Key_J);
        QObject *page = w.window->findChild<QObject *>("sessionsView");
        QTRY_VERIFY(page->property("visible").toBool());
        QTest::keyClick(w.window, Qt::Key_Down);
        QCOMPARE(page->property("selected").toInt(), 1);
        QTest::keyClick(w.window, Qt::Key_Delete);
        QCOMPARE(log.sessions().first().toMap().value("entries").toList().size(), 1);
        QTest::keyClick(w.window, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(log.sessions().first().toMap().value("entries").toList().size(), 2);
        QTest::keyClick(w.window, Qt::Key_Up);
        QTest::keyClick(w.window, Qt::Key_Return);
        QVERIFY(page->property("titling").toString() != "");
        QTest::qWait(100);
        for (const char ch : QByteArray("Docks"))
            QTest::keyClick(w.window, ch);
        QTest::keyClick(w.window, Qt::Key_Return);
        QCOMPARE(page->property("titling").toString(), QString());
        QCOMPARE(log.sessions().first().toMap().value("title").toString(), QString("Docks"));
        QTest::keyClick(w.window, Qt::Key_Escape);
        QTRY_COMPARE(w.window->property("view").toString(), QString("overview"));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join("\n")));
    }

    void backupsKeepWhatMattersAndPutItBack() {
        QTemporaryDir dir;
        const QString f = dir.path();
        const auto read = [&](const QString &rel) {
            QFile file(f + "/" + rel);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(missing)");
        };
        write(f + "/characters.json", kStore);
        write(f + "/session-log.json", "{\"entries\": []}");
        write(f + "/encounter.json", "{\"list\": []}");
        write(f + "/Hollis.pdf", "%PDF sheet one");
        write(f + "/Hollis.pdf.bak", "%PDF the helper's own");
        write(f + "/.charkeep-window.ini", "[ui]\n");
        QDir().mkpath(f + "/pictures");
        write(f + "/pictures/hollis-token-1.png", "png bytes");
        QCOMPARE(DataFolder::contents(f), QStringList({"Hollis.pdf", "characters.json", "encounter.json",
                                                       "pictures/hollis-token-1.png", "session-log.json"}));

        QString error;
        const QString first = DataFolder::backUp(f, "start", true, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(!first.isEmpty());
        QVERIFY(QFileInfo::exists(f + "/backups/" + first + "/pictures/hollis-token-1.png"));
        QVERIFY(!QFileInfo::exists(f + "/backups/" + first + "/Hollis.pdf.bak"));
        QVERIFY(!QFileInfo::exists(f + "/backups/" + first + "/.charkeep-window.ini"));
        // Nothing changed: no second backup.
        QCOMPARE(DataFolder::backUp(f, "start", true, &error), QString());
        QVERIFY(error.isEmpty());
        QCOMPARE(DataFolder::list(f).size(), 1);
        QCOMPARE(DataFolder::list(f).first().toMap().value("characters").toInt(), 4);
        QCOMPARE(DataFolder::list(f).first().toMap().value("reason").toString(), QString("start"));

        // Things go wrong: the list rewritten, a picture gone, the sheet changed.
        const QByteArray list = read("characters.json");
        write(f + "/characters.json", "{\"version\": 1, \"characters\": []}");
        QFile::remove(f + "/pictures/hollis-token-1.png");
        write(f + "/Hollis.pdf", "%PDF sheet two");
        write(f + "/pictures/hollis-token-2.png", "a newer picture");
        QVERIFY(DataFolder::restore(f, first, &error));
        QCOMPARE(read("characters.json"), list);
        QCOMPARE(read("pictures/hollis-token-1.png"), QByteArray("png bytes"));
        QCOMPARE(read("Hollis.pdf"), QByteArray("%PDF sheet one"));
        QCOMPARE(read("pictures/hollis-token-2.png"), QByteArray("a newer picture"));   // left as it was

        // A damaged backup, or a name from outside, changes nothing.
        write(f + "/backups/" + first + "/characters.json", "tampered");
        write(f + "/characters.json", "{\"version\": 1, \"characters\": []}");
        QVERIFY(!DataFolder::restore(f, first, &error));
        QCOMPARE(error, QString("backup-damaged"));
        QCOMPARE(read("characters.json"), QByteArray("{\"version\": 1, \"characters\": []}"));
        QVERIFY(!DataFolder::restore(f, "../" + first, &error));
        QVERIFY(!DataFolder::restore(f, "", &error));

        // Only the newest are kept, and a half-made one is cleared away.
        for (int i = 0; i < 4; ++i) {
            write(f + "/session-log.json", QByteArray("{\"n\": ") + QByteArray::number(i) + "}");
            QVERIFY(!DataFolder::backUp(f, "auto", true, &error).isEmpty());
        }
        QDir().mkpath(f + "/backups/.new-half");
        QCOMPARE(DataFolder::list(f).size(), 5);
        DataFolder::prune(f, 2);
        QCOMPARE(DataFolder::list(f).size(), 2);
        QVERIFY(!QFileInfo::exists(f + "/backups/.new-half"));
        QCOMPARE(QDir(f + "/backups").entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden).size(), 2);
    }

    void dataFolderMovesWithoutLosingAnything() {
        QTemporaryDir dir;
        const QString f = dir.path();
        // Where a chosen folder leads.
        QDir().mkpath(f + "/empty");
        QDir().mkpath(f + "/OneDrive/Work");
        QDir().mkpath(f + "/charkeep");
        write(f + "/charkeep/notes.txt", "x");
        QDir().mkpath(f + "/Shared");
        write(f + "/Shared/characters.json", kStore);
        QCOMPARE(DataFolder::target(f + "/empty"), f + "/empty");
        QCOMPARE(DataFolder::target(f + "/OneDrive"), f + "/OneDrive/CharKeep");
        QCOMPARE(DataFolder::target(f + "/charkeep"), f + "/charkeep");
        QCOMPARE(DataFolder::target(f + "/Shared"), f + "/Shared");

        // The app on a list of its own; the folder chosen in Settings.
        Table table;
        Backend backend(table.store(), table.helper());
        FakePicker picker;
        backend.setFilePicker(&picker);
        QVERIFY(!backend.dataFolderFixed());
        QDir().mkpath(table.dir.filePath("pictures"));
        write(table.dir.filePath("pictures/hollis-token-1.png"), "png bytes");
        QVERIFY(!backend.backUpIfChanged("start").isEmpty());
        QCOMPARE(backend.backups().size(), 1);

        backend.chooseDataFolder();
        QCOMPARE(picker.folders, 1);
        // Inside the folder itself: refused.
        emit picker.openSelected(QUrl::fromLocalFile(table.dir.filePath("pictures")));
        QCOMPARE(backend.dataNote().value("kind").toString(), QString("inside"));
        QVERIFY(backend.pendingFolder().isEmpty());
        // Somewhere new: asks first, and copies.
        backend.chooseDataFolder();
        emit picker.openSelected(QUrl::fromLocalFile(f + "/OneDrive"));
        QCOMPARE(backend.pendingFolder().value("mode").toString(), QString("copy"));
        QCOMPARE(backend.pendingFolder().value("path").toString(), f + "/OneDrive/CharKeep");
        QSignalSpy restart(&backend, &Backend::restartWanted);
        backend.confirmDataFolder();
        QCOMPARE(restart.count(), 1);
        const QString moved = f + "/OneDrive/CharKeep";
        QVERIFY(QFileInfo::exists(moved + "/characters.json"));
        QVERIFY(QFileInfo::exists(moved + "/pictures/hollis-token-1.png"));
        QCOMPARE(DataFolder::list(moved).size(), 1);               // the backups went along
        QVERIFY(QFileInfo::exists(table.store()));                // the old folder is left as it was
        QVERIFY(!QFileInfo::exists(moved + "/.characters.json.part"));
        QCOMPARE(DataFolder::chosen(table.dir.filePath(".charkeep-window.ini")), moved);

        // A folder that already has characters: used as it is, never written over.
        write(f + "/Shared/session-log.json", "theirs");
        backend.chooseDataFolder();
        emit picker.openSelected(QUrl::fromLocalFile(f + "/Shared"));
        QCOMPARE(backend.pendingFolder().value("mode").toString(), QString("use"));
        QCOMPARE(backend.pendingFolder().value("characters").toInt(), 4);
        backend.confirmDataFolder();
        QCOMPARE(restart.count(), 2);
        QFile theirs(f + "/Shared/session-log.json");
        QVERIFY(theirs.open(QIODevice::ReadOnly));
        QCOMPARE(theirs.readAll(), QByteArray("theirs"));
        QCOMPARE(DataFolder::chosen(table.dir.filePath(".charkeep-window.ini")), f + "/Shared");

        // Cancelled: nothing happens.
        backend.chooseDataFolder();
        emit picker.openSelected(QUrl::fromLocalFile(f + "/empty"));
        backend.cancelDataFolder();
        QVERIFY(backend.pendingFolder().isEmpty());
        QCOMPARE(restart.count(), 2);
        QVERIFY(QDir(f + "/empty").isEmpty());
    }

    void restoringABackupReloadsTheApp() {
        Table table;
        Backend backend(table.store(), table.helper());
        QVERIFY(backend.changeHp("7"));           // the session log has a line
        QVERIFY(!backend.backUpIfChanged("start").isEmpty());
        const QString name = backend.backups().first().toMap().value("name").toString();
        const int hp = table.character("hollis").value("hp").toObject().value("current").toInt();
        QVERIFY(backend.changeHp("10"));
        QCOMPARE(table.character("hollis").value("hp").toObject().value("current").toInt(), hp - 10);

        backend.restoreBackup(name);
        QCOMPARE(backend.dataNote().value("kind").toString(), QString("restored"));
        QCOMPARE(table.character("hollis").value("hp").toObject().value("current").toInt(), hp);
        QCOMPARE(backend.character().value("hp").toMap().value("current").toInt(), hp);
        // What was there before the restore is a backup of its own.
        QCOMPARE(backend.backups().size(), 2);
        QCOMPARE(backend.backups().first().toMap().value("reason").toString(), QString("beforeRestore"));

        // A backup now has the restored state; a second one, nothing new.
        backend.backUpNow();
        QCOMPARE(backend.dataNote().value("kind").toString(), QString("backedUp"));
        QCOMPARE(backend.backups().size(), 3);
        backend.backUpNow();
        QCOMPARE(backend.dataNote().value("kind").toString(), QString("unchanged"));
        QCOMPARE(backend.backups().size(), 3);
    }

    void updatesSayWhenANewerOneIsOut() {
        QCOMPARE(Updates::compare("1.10.0", "1.9.2"), 1);
        QCOMPARE(Updates::compare("v1.8.0", "1.8.0"), 0);
        QCOMPARE(Updates::compare("1.8.0", "2.0.0"), -1);
        QCOMPARE(Updates::compare("latest", "1.0.0"), 0);      // not a version: never newer

        QTemporaryDir dir;
        const QString ini = dir.filePath("charkeep.ini"), feed = dir.filePath("latest.json");
        const auto release = [&](const QString &tag, const QString &url = {}, bool pre = false) {
            const QString link = url.isEmpty() ? "https://github.com/merzeria/charkeep/releases/tag/" + tag : url;
            write(feed, QJsonDocument(QJsonObject{{"tag_name", tag}, {"html_url", link}, {"prerelease", pre}, {"draft", false}}).toJson());
        };
        qint64 clock = 1797400000000;
        const auto ask = [&](Updates &u, bool force = false) {
            u.setNow(clock);
            u.check(force);
            QTRY_VERIFY(!u.busy());
        };

        release("v1.9.0");
        Updates u(ini, "1.8.0", QUrl::fromLocalFile(feed));
        QSignalSpy changed(&u, &Updates::changed);
        QVERIFY(!u.available());
        ask(u);
        QVERIFY(u.available());
        QCOMPARE(u.latest(), QString("1.9.0"));

        // Asked once a day, not more.
        release("v2.0.0");
        clock += 60 * 60 * 1000;
        ask(u);
        QCOMPARE(u.latest(), QString("1.9.0"));
        clock += 24LL * 60 * 60 * 1000;
        ask(u);
        QCOMPARE(u.latest(), QString("2.0.0"));

        // Not now: quiet until a newer one, also after a restart.
        u.dismiss();
        QVERIFY(!u.available());
        {
            Updates again(ini, "1.8.0", QUrl::fromLocalFile(feed));
            QCOMPARE(again.latest(), QString("2.0.0"));
            QVERIFY(!again.available());
        }
        release("v2.1.0");
        ask(u, true);
        QVERIFY(u.available());

        // What isn't a release of CharKeep changes nothing.
        release("v9.0.0", "https://example.com/charkeep.exe");
        ask(u, true);
        release("v9.0.0", {}, true);
        ask(u, true);
        release("nightly");
        ask(u, true);
        write(feed, "not json");
        ask(u, true);
        QCOMPARE(u.latest(), QString("2.1.0"));

        // A newer or the same version running: nothing to say.
        Updates same(ini, "2.1.0", QUrl::fromLocalFile(feed));
        QVERIFY(!same.available());

        // Switched off: says nothing and asks nothing, also after a restart.
        u.setEnabled(false);
        QVERIFY(!u.available());
        release("v3.0.0");
        ask(u, true);
        QCOMPARE(u.latest(), QString("2.1.0"));
        Updates off(ini, "1.8.0", QUrl::fromLocalFile(feed));
        QVERIFY(!off.enabled());

        // A build that doesn't know its version never asks.
        Updates unknown(dir.filePath("other.ini"), "", QUrl::fromLocalFile(feed));
        unknown.check(true);
        QVERIFY(!unknown.busy());
        QVERIFY(!unknown.available());
    }

    void updateNoticeInTheWindow() {
        QCoreApplication::setApplicationVersion("1.8.0");
        Window w;
        QCoreApplication::setApplicationVersion(QString());
        QVERIFY(QTest::qWaitForWindowExposed(w.window));
        std::function<QQuickItem *(QQuickItem *, const QString &)> find = [&](QQuickItem *i, const QString &name) -> QQuickItem * {
            if (i->objectName() == name) return i;
            for (QQuickItem *c : i->childItems()) if (QQuickItem *f = find(c, name)) return f;
            return nullptr;
        };
        QQuickItem *notice = find(w.window->contentItem(), "updateNotice");
        QVERIFY(notice);
        QVERIFY(!notice->isVisible());
        w.backend.updates()->arrived(QJsonDocument(QJsonObject{{"tag_name", "v1.9.0"},
            {"html_url", "https://github.com/merzeria/charkeep/releases/tag/v1.9.0"}}).toJson());
        QTRY_VERIFY(notice->isVisible());
        QQuickItem *later = find(w.window->contentItem(), "updateDismissButton");
        QVERIFY(later);
        QMetaObject::invokeMethod(later, "clicked");
        QTRY_VERIFY(!notice->isVisible());
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join("\n")));
    }

    void samplePartyStaysApart() {
        Table table;
        const QString ini = table.dir.filePath(".charkeep-window.ini");
        const QByteArray mine = [&] { QFile f(table.store()); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }();
        QString sample;
        {
            Backend backend(table.store(), table.helper());
            QVERIFY(!backend.sample());
            sample = backend.sampleFolder();
            QSignalSpy restart(&backend, &Backend::restartWanted);
            backend.startSample();
            QCOMPARE(restart.count(), 1);
            QVERIFY(QSettings(ini, QSettings::IniFormat).value("data/sample").toBool());
            QVERIFY(QFileInfo(sample + "/.charkeep-sample").isFile());
            QVERIFY(QFileInfo(sample + "/session-log.json").isFile());
            QVERIFY(QFileInfo(sample + "/characters.json").permissions() & QFileDevice::WriteOwner);
        }
        // The app on the sample: the made-up characters, and the folder in use
        // is never cleared.
        {
            Backend onSample(sample + "/characters.json", table.helper());
            QCOMPARE(onSample.characters().size(), 3);
            QVERIFY(QFileInfo(sample + "/characters.json").isFile());   // in use: never removed
        }
        // Back on the user's own list: the sample is cleared, theirs is as it was.
        QSettings(ini, QSettings::IniFormat).remove("data/sample");
        {
            Backend backend(table.store(), table.helper());
            QVERIFY(!QFileInfo::exists(sample));
            QFile f(table.store());
            QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(f.readAll(), mine);
        }
        // A folder without the mark is never removed.
        QDir().mkpath(sample);
        write(sample + "/characters.json", kStore);
        {
            Backend backend(table.store(), table.helper());
            QVERIFY(QFileInfo::exists(sample + "/characters.json"));
        }
    }

    void welcomeShowsTheWaysToStart() {
        Window w;
        FakePicker picker;
        w.backend.setFilePicker(&picker);
        QVERIFY(QTest::qWaitForWindowExposed(w.window));
        write(w.table.store(), "{\"version\": 1, \"characters\": []}");
        QTRY_COMPARE(w.backend.characters().size(), 0);
        std::function<QQuickItem *(QQuickItem *, const QString &)> find = [&](QQuickItem *i, const QString &name) -> QQuickItem * {
            if (i->objectName() == name) return i;
            for (QQuickItem *c : i->childItems()) if (QQuickItem *f = find(c, name)) return f;
            return nullptr;
        };
        QQuickItem *welcome = find(w.window->contentItem(), "welcomeView");
        QVERIFY(welcome);
        QTRY_VERIFY(welcome->isVisible());
        QQuickItem *pdf = find(welcome, "welcomeAddPdf"), *build = find(welcome, "welcomeBuild"), *sample = find(welcome, "welcomeSample");
        QVERIFY(pdf && build && sample);
        QVERIFY(sample->isVisible());
        QTRY_VERIFY(pdf->width() > 150);
        QTest::mouseClick(w.window, Qt::LeftButton, {}, pdf->mapToScene(QPointF(pdf->width() / 2, pdf->height() / 2)).toPoint());
        QTRY_COMPARE(picker.asked, 1);
        QTest::mouseClick(w.window, Qt::LeftButton, {}, build->mapToScene(QPointF(build->width() / 2, build->height() / 2)).toPoint());
        QTRY_VERIFY(w.builder.active());
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join("\n")));
    }

    void aCharacterTravelsAsOneFile() {
        const QByteArray png("\x89PNG\r\n\x1a\n token pixels", 21), jpg("\xff\xd8\xff portrait pixels", 19);
        const QByteArray pdf("%PDF-1.7 Hollis's sheet");
        Table mine;
        QString shared;
        {
            write(mine.dir.filePath("Hollis.pdf"), pdf);
            QDir().mkpath(mine.dir.filePath("pictures"));
            write(mine.dir.filePath("pictures/hollis-token-11.png"), png);
            write(mine.dir.filePath("pictures/hollis-portrait-12.jpg"), jpg);
            {
                QFile f(mine.store());
                QVERIFY(f.open(QIODevice::ReadOnly));
                QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
                QJsonArray list = root.value("characters").toArray();
                for (qsizetype i = 0; i < list.size(); ++i) {
                    QJsonObject o = list[i].toObject();
                    if (o.value("id") != "hollis")
                        continue;
                    o["pdf"] = "Hollis.pdf";
                    o["build"] = QJsonObject{{"picture", QJsonObject{{"token", "pictures/hollis-token-11.png"},
                                                                     {"portrait", "pictures/hollis-portrait-12.jpg"},
                                                                     {"style", "ink"}}}};
                    list[i] = o;
                }
                root["characters"] = list;
                write(mine.store(), QJsonDocument(root).toJson());
            }
            Backend backend(mine.store(), mine.helper());
            backend.shareCharacter("hollis");
            QCOMPARE(backend.notice().value("kind").toString(), QString("shared"));
            shared = backend.notice().value("path").toString();
            QCOMPARE(QFileInfo(shared).fileName(), QString("Hollis.charkeep"));
            QVERIFY(backend.notice().value("sheet").toBool());
            QVERIFY(backend.notice().value("pictures").toBool());
            QFile f(shared);
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QJsonObject doc = QJsonDocument::fromJson(f.readAll()).object();
            const QJsonObject c = doc.value("character").toObject();
            QVERIFY(!c.contains("id"));
            QVERIFY(!c.contains("pdf"));                     // paths stay on this computer
            QCOMPARE(c.value("build").toObject().value("picture").toObject(), QJsonObject({{"style", "ink"}}));
            QCOMPARE(QStringList(doc.value("files").toObject().keys()), QStringList({"portrait", "sheet", "token"}));
        }

        // A table where Hollis is already: the shared one comes in beside, whole.
        Table theirs;
        Backend backend(theirs.store(), theirs.helper());
        const int before = backend.characters().size();
        backend.importPdf(shared);                            // what the file chooser hands over
        QCOMPARE(backend.characters().size(), before + 1);
        QCOMPARE(backend.notice().value("kind").toString(), QString("received"));
        const QJsonObject c = theirs.character("hollis-2");
        QCOMPARE(c.value("name").toString(), QString("Hollis"));
        QCOMPARE(c.value("pdf").toString(), QString("Hollis.pdf"));
        QCOMPARE(c.value("hp").toObject(), mine.character("hollis").value("hp").toObject());
        const QJsonObject picture = c.value("build").toObject().value("picture").toObject();
        QCOMPARE(picture.value("style").toString(), QString("ink"));
        const auto read = [&](const QString &rel) {
            QFile f(theirs.dir.filePath(rel));
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        QVERIFY(picture.value("token").toString().startsWith("pictures/hollis-2-token-"));
        QCOMPARE(read(picture.value("token").toString()), png);
        QCOMPARE(read(picture.value("portrait").toString()), jpg);
        QCOMPARE(read("Hollis.pdf"), pdf);
        QVERIFY(QFileInfo::exists(shared));                   // the shared file is left as it was
        // The same file again: a third Hollis, a sheet beside the first, nothing written over.
        backend.importPdf(shared);
        QCOMPARE(theirs.character("hollis-3").value("pdf").toString(), QString("Hollis 2.pdf"));
        QCOMPARE(read("Hollis.pdf"), pdf);
    }

    void aSharedFileIsTakenWithCare() {
        Table table;
        Backend backend(table.store(), table.helper());
        const int before = backend.characters().size();
        const QString path = table.dir.filePath("odd.charkeep");
        // Not a shared character at all.
        write(path, "{\"charkeep\": \"something else\", \"version\": 1, \"character\": {\"name\": \"X\"}}");
        backend.importPdf(path);
        QCOMPARE(backend.error(), QString("not-shared"));
        QCOMPARE(backend.characters().size(), before);
        // A character with paths and fields of its own, and files that aren't what they say.
        const QJsonObject doc{
            {"charkeep", "character"}, {"version", 1},
            {"character", QJsonObject{{"id", "hollis"}, {"name", "Mal\u0007lory"}, {"className", "Rogue"},
                                      {"pdf", "/etc/passwd"}, {"surprise", "yes"},
                                      {"build", QJsonObject{{"picture", QJsonObject{{"token", "../../outside.png"}}}}}}},
            {"files", QJsonObject{{"sheet", QJsonObject{{"name", "../x.pdf"}, {"data", QString::fromLatin1(QByteArray("not a pdf").toBase64())}}},
                                  {"token", QJsonObject{{"ext", "png"}, {"data", QString::fromLatin1(QByteArray("\xff\xd8\xff jpeg", 8).toBase64())}}},
                                  {"full", QJsonObject{{"ext", "exe"}, {"data", QString::fromLatin1(QByteArray("MZ").toBase64())}}}}}};
        write(path, QJsonDocument(doc).toJson());
        backend.importPdf(path);
        QCOMPARE(backend.characters().size(), before + 1);
        const QJsonObject c = table.character("mal-lory");
        QCOMPARE(c.value("name").toString(), QString("Mal lory"));
        QCOMPARE(c.value("pdf").toString(), QString());
        QVERIFY(!c.contains("surprise"));
        QVERIFY(!c.value("build").toObject().contains("picture"));
        QVERIFY(!QFileInfo::exists(table.dir.filePath("pictures")));
        QVERIFY(QDir(table.dir.path()).entryList({"*.pdf"}).isEmpty());
        QVERIFY(!QFileInfo::exists(table.dir.filePath("hollis")));
    }

    void aDoubleClickedSharedFileIsAdded() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.shareCharacter("mira");
        const QString file = backend.notice().value("path").toString();
        // Deep in folders with long names, as a download can be.
        QString deep = table.dir.filePath("Downloads");
        for (int i = 0; i < 6; ++i)
            deep += "/a folder with quite a long name æøå " + QString::number(i);
        QDir().mkpath(deep);
        const QString moved = deep + "/Mira.charkeep";
        QVERIFY(QFile::copy(file, moved));
        QVERIFY(moved.size() > 256);

        QCOMPARE(Backend::sharedFile(moved), moved);
        QCOMPARE(Backend::sharedFile(QUrl::fromLocalFile(moved).toString()), moved);
        QCOMPARE(Backend::sharedFile("mira"), QString());                       // a character's id
        QCOMPARE(Backend::sharedFile(table.store()), QString());               // not a shared file
        QCOMPARE(Backend::sharedFile(deep + "/missing.charkeep"), QString());

        // A second start hands the file to the CharKeep that's open.
        SingleInstance first(table.store());
        QVERIFY(first.listen());
        QSignalSpy got(&first, &SingleInstance::messageReceived);
        SingleInstance second(table.store());
        QVERIFY(second.handOff(Backend::sharedFile(moved)));
        QTRY_COMPARE(got.count(), 1);
        const int before = backend.characters().size();
        QVERIFY(backend.openArgument(got.first().first().toString()));
        QCOMPARE(backend.characters().size(), before + 1);
        QCOMPARE(backend.notice().value("kind").toString(), QString("received"));
        QVERIFY(!backend.openArgument("mira"));
    }

    void settingsKeepKeysApart() {
        QTemporaryDir dir;
        const QString ini = dir.path() + "/settings.ini";
        {
            Settings settings(ini);
            QVERIFY(!settings.mouseMode());
            QCOMPARE(settings.keys().value("party").toString(), QString("P"));
            // Taken where both work; fine where they don't meet.
            QCOMPARE(settings.setKey("log", "E"), QString("equipment"));
            QCOMPARE(settings.setKey("shortRest", "T"), QString());          // T attunes, but only on the equipment
            QCOMPARE(settings.setKey("log", "Down"), QString("fixed"));
            QCOMPARE(settings.setKey("log", "5"), QString("fixed"));
            QCOMPARE(settings.setKey("log", "Ctrl+C"), QString("fixed"));
            QCOMPARE(settings.setKey("log", ""), QString("empty"));
            QCOMPARE(settings.setKey("log", "Ctrl+J"), QString());
            QCOMPARE(settings.keyText("log"), QString("Ctrl+J"));
            settings.setMouseMode(true);
        }
        {
            Settings settings(ini);       // kept
            QVERIFY(settings.mouseMode());
            QCOMPARE(settings.keys().value("log").toString(), QString("Ctrl+J"));
            QCOMPARE(settings.keys().value("shortRest").toString(), QString("T"));
            // Back to R: and back to its own default, if another had it.
            QCOMPARE(settings.setKey("attune", "Y"), QString());
            settings.resetKey("shortRest");
            QCOMPARE(settings.keys().value("shortRest").toString(), QString("R"));
            settings.resetKeys();
            QCOMPARE(settings.keys().value("log").toString(), QString("J"));
            QCOMPARE(settings.keys().value("attune").toString(), QString("T"));
        }
        // Two keys swapped, one at a time, come back swapped.
        {
            Settings settings(ini);
            QCOMPARE(settings.setKey("equipment", "Y"), QString());
            QCOMPARE(settings.setKey("log", "E"), QString());
            QCOMPARE(settings.setKey("equipment", "J"), QString());
        }
        QCOMPARE(Settings(ini).keys().value("log").toString(), QString("E"));
        QCOMPARE(Settings(ini).keys().value("equipment").toString(), QString("J"));
        // A file changed by hand into a clash keeps the defaults.
        QSettings(ini, QSettings::IniFormat).setValue("keys/log", "M");
        QCOMPARE(Settings(ini).keys().value("log").toString(), QString("J"));
        QCOMPARE(Settings(ini).keys().value("equipment").toString(), QString("E"));
        // The key pressed: ? is ?, even if Shift reached it; Shift+A stays.
        QCOMPARE(Settings::sequenceFrom(Qt::Key_Question, Qt::ShiftModifier, "?"), QString("?"));
        QCOMPARE(Settings::sequenceFrom(Qt::Key_A, Qt::ShiftModifier, "A"), QString("Shift+A"));
        QCOMPARE(Settings::sequenceFrom(Qt::Key_Control, Qt::ControlModifier, ""), QString());
        QCOMPARE(Settings::sequenceFrom(Qt::Key_K, Qt::ControlModifier, "\x0b"), QString("Ctrl+K"));
    }

    void lettersBeyondEnglishWork() {
        // A name with æ, ø and å: kept as it is, with an id spelled out.
        Table table;
        Backend backend(table.store(), table.helper());
        const QString id = backend.addCharacter({{"name", QString::fromUtf8("Bjørn Ærø")}, {"className", "Fighter"}});
        QCOMPARE(id, QString("bjoern-aeroe"));
        QCOMPARE(backend.addCharacter({{"name", QString::fromUtf8("Zoë Åse")}, {"className", "Fighter"}}), QString("zoe-aase"));
        backend.selectId(id);
        QCOMPARE(backend.character().value("name").toString(), QString::fromUtf8("Bjørn Ærø"));
        backend.makeCard();
        QTRY_COMPARE(backend.notice().value("kind").toString(), QString("card"));
        QCOMPARE(QFileInfo(backend.notice().value("path").toString()).fileName(), QString::fromUtf8("Bjørn Ærø card.pdf"));
        // A Danish keyboard's own keys can be given to an action.
        QTemporaryDir dir;
        Settings settings(dir.path() + "/settings.ini");
        const QString ae = Settings::sequenceFrom(Qt::Key_AE, Qt::NoModifier, QString::fromUtf8("æ"));
        QCOMPARE(ae, QString::fromUtf8("Æ"));
        QCOMPARE(Settings::sequenceFrom(Qt::Key_Ooblique, Qt::ShiftModifier, QString::fromUtf8("Ø")), QString::fromUtf8("Shift+Ø"));
        QCOMPARE(settings.setKey("log", ae), QString());
        QCOMPARE(settings.keyText("log"), QString::fromUtf8("Æ"));
        QCOMPARE(Settings(dir.path() + "/settings.ini").keys().value("log").toString(), QString::fromUtf8("Æ"));
    }

    void danishKeysWorkInTheWindow() {
        Window w;
        QVERIFY(QTest::qWaitForWindowExposed(w.window));
        QCOMPARE(w.backend.settings()->setKey("log", QString::fromUtf8("Å")), QString());
        QTest::keyClick(w.window, Qt::Key_Aring, Qt::NoModifier);
        QTRY_COMPARE(w.window->property("view").toString(), QString("log"));
        // And typed into a note as they are.
        QTest::keyClick(w.window, Qt::Key_A);
        QObject *field = w.window->findChild<QObject *>("sessionNoteField");
        QTRY_VERIFY(field->property("activeFocus").toBool());
        QTest::keyClick(w.window, Qt::Key_AE, Qt::NoModifier);
        QTest::keyClick(w.window, Qt::Key_Ooblique, Qt::NoModifier);
        QTest::keyClick(w.window, Qt::Key_Aring, Qt::NoModifier);
        QTest::keyClick(w.window, Qt::Key_Return);
        const QVariantList entries = w.backend.sessionLog()->sessions().first().toMap().value("entries").toList();
        QCOMPARE(entries.last().toMap().value("text").toString(), QString::fromUtf8("æøå"));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join("\n")));
    }

    void settingsPageChangesKeysAndMode() {
        Window w;
        QVERIFY(QTest::qWaitForWindowExposed(w.window));
        Settings &settings = *w.backend.settings();
        // The page menu goes to the settings.
        QObject *menu = w.window->findChild<QObject *>("pageMenu");
        QVERIFY(menu);
        QTest::keyClick(w.window, Qt::Key_Comma, Qt::ControlModifier);
        QTRY_COMPARE(w.window->property("view").toString(), QString("settings"));
        QObject *page = w.window->findChild<QObject *>("settingsView");
        // Down to the log's key, Enter, and a new key: Y.
        const QVariantList actions = settings.actions();
        int log = 0;
        while (actions.at(log).toMap().value("id") != "log")
            ++log;
        for (int i = 0; i < log; ++i)
            QTest::keyClick(w.window, Qt::Key_Down);
        QTest::keyClick(w.window, Qt::Key_Return);
        QTRY_VERIFY(page->property("capturing").toBool());
        QTest::keyClick(w.window, Qt::Key_E);              // the equipment's: refused
        QVERIFY(!page->property("capturing").toBool());
        QVERIFY(page->property("note").toString().contains("Equipment"));
        QCOMPARE(settings.keys().value("log").toString(), QString("J"));
        QTest::keyClick(w.window, Qt::Key_Return);
        QTRY_VERIFY(page->property("capturing").toBool());
        QTest::keyClick(w.window, Qt::Key_Y);
        QCOMPARE(settings.keys().value("log").toString(), QString("Y"));
        QCOMPARE(w.window->property("view").toString(), QString("settings"));   // taken, not acted on
        // The new key works, the old one doesn't.
        QTest::keyClick(w.window, Qt::Key_Escape);
        QTRY_COMPARE(w.window->property("view").toString(), QString("overview"));
        QTest::keyClick(w.window, Qt::Key_J);
        QCOMPARE(w.window->property("view").toString(), QString("overview"));
        QTest::keyClick(w.window, Qt::Key_Y);
        QTRY_COMPARE(w.window->property("view").toString(), QString("log"));
        // Delete on the settings puts it back.
        QTest::keyClick(w.window, Qt::Key_Comma, Qt::ControlModifier);
        QTRY_COMPARE(w.window->property("view").toString(), QString("settings"));
        QCOMPARE(page->property("selected").toInt(), log);
        QTest::keyClick(w.window, Qt::Key_Delete);
        QCOMPARE(settings.keys().value("log").toString(), QString("J"));

        // Mouse mode: no keys on the buttons.
        QObject *show = w.window->findChild<QObject *>("addFromPdfButton");
        QCOMPARE(show->property("text").toString(), QString("Add from PDF  (I)"));
        settings.setMouseMode(true);
        QCOMPARE(show->property("text").toString(), QString("Add from PDF"));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join("\n")));
    }

    void rowMenuDoesWhatTheKeysDo() {
        Window w;
        QVERIFY(QTest::qWaitForWindowExposed(w.window));
        w.backend.settings()->setMouseMode(true);
        w.backend.selectId("mira");
        w.backend.addSpell({{"name", "Mage Armor"}, {"level", 1}});
        QTest::keyClick(w.window, Qt::Key_M);
        QTRY_COMPARE(w.window->property("view").toString(), QString("spells"));
        QObject *spells = w.window->findChild<QObject *>("spellsView");
        QVariant result;
        QVERIFY(QMetaObject::invokeMethod(spells, "rowActions", Q_RETURN_ARG(QVariant, result)));
        const QJSValue list = result.value<QJSValue>();
        QStringList texts;
        QJSValue remove;
        for (int i = 0; i < list.property("length").toInt(); ++i) {
            texts << list.property(i).property("text").toString();
            if (texts.last() == "Remove it")
                remove = list.property(i).property("run");
        }
        QCOMPARE(texts, QStringList({"Cast it", "Prepare it", "Remove it"}));      // mouse mode: no keys
        QVERIFY(remove.isCallable());
        remove.call();
        QTRY_VERIFY(w.backend.character().value("extras").toMap().value("spells").toList().isEmpty());
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join("\n")));
    }

    void theDmSeesWhatTheyNeed() {
        Table table;
        Backend backend(table.store(), table.helper());
        Encounter &fight = *backend.encounter();
        fight.setRoller([](int sides) { return sides == 20 ? 10 : 3; });
        fight.addParty();
        QCOMPARE(fight.addMonster({{"name", "Goblin"}, {"count", 2}, {"hp", "7"}, {"ac", 15}, {"init", 2},
                                   {"ref", "srd_goblin"}}), QString());
        QCOMPARE(fight.addMonster({{"name", "Shadow"}, {"hp", "16"}, {"ref", "../bad"}}), QString());
        auto rowOf = [&](const QString &name) {
            for (const QVariant &v : fight.rows())
                if (v.toMap().value("name").toString() == name)
                    return v.toMap();
            return QVariantMap();
        };
        // A character's saves, passives and skills come with their row.
        const QVariantMap hollis = rowOf("Hollis");
        QVERIFY(hollis.value("known").toBool());
        QCOMPARE(hollis.value("saves").toMap().size(), 6);
        QCOMPARE(hollis.value("passiveInsight").toInt(), 10 + hollis.value("skills").toMap().value("insight").toInt());
        // The goblins' stat block is fetched once, the shadow's never.
        QVERIFY(rowOf("Shadow").value("ref").toString().isEmpty());
        fight.loadBlocks();
        QTRY_VERIFY(fight.blocks().contains("srd_goblin"));
        QCOMPARE(table.calls().count("creature srd_goblin"), 1);
        fight.loadBlocks();
        QTest::qWait(100);
        QCOMPARE(table.calls().count("creature "), 1);
        QCOMPARE(rowOf("Goblin 1").value("skills").toMap().value("stealth").toInt(), 6);
        QCOMPARE(rowOf("Goblin 2").value("passive").toInt(), 9);

        // Everyone makes a DC 12 Dexterity save; the d20 shows 10.
        fight.groupRoll("save:dex", "everyone", 12, "normal");
        QVariantList results = fight.group().value("results").toList();
        QCOMPARE(results.size(), 6);
        for (const QVariant &v : results) {
            const QVariantMap r = v.toMap();
            QCOMPARE(r.value("total").toInt(), 10 + r.value("bonus").toInt());
            QCOMPARE(r.value("pass").toBool(), r.value("total").toInt() >= 12);
            QCOMPARE(r.value("known").toBool(), r.value("name") != "Shadow");
        }
        // The monsters hide: Stealth +6 for the goblins, Dexterity for none.
        fight.groupRoll("check:stealth", "monsters", 0, "adv");
        results = fight.group().value("results").toList();
        QCOMPARE(results.size(), 3);
        QCOMPARE(results.at(0).toMap().value("bonus").toInt(), 6);
        QCOMPARE(results.at(0).toMap().value("rolls").toList().size(), 2);
        QVERIFY(!results.at(0).toMap().contains("pass"));
        fight.groupRoll("save:luck", "everyone", 10, "normal");      // no such roll
        QCOMPARE(fight.group().value("what").toString(), QString("check:stealth"));

        // Concentration: a character's is their own; damage asks for a save,
        // and going down ends it.
        const QString key = hollis.value("key").toString();
        fight.setConcentration(key, "Bless");
        QCOMPARE(table.character("hollis").value("extras").toObject().value("table").toObject().value("concentration").toString(),
                 QString("Bless"));
        QVERIFY(fight.changeHp(key, "24"));
        QVERIFY2(fight.notice().contains("DC 12 Constitution"), qPrintable(fight.notice()));
        fight.clearNotice();
        QVERIFY(fight.changeHp(key, "+5"));
        QVERIFY(fight.notice().isEmpty());
        QVERIFY(fight.changeHp(key, "999"));
        QVERIFY2(fight.notice().contains("concentration on Bless ends"), qPrintable(fight.notice()));
        QVERIFY(!table.character("hollis").value("extras").toObject().value("table").toObject().contains("concentration"));
        // A monster's stays in the fight.
        const QString goblin = rowOf("Goblin 1").value("key").toString();
        fight.setConcentration(goblin, "Hex");
        QCOMPARE(rowOf("Goblin 1").value("concentration").toString(), QString("Hex"));

        // Dice for a monster's attack.
        const QVariantMap hit = fight.rollDice("1d20+4");
        QCOMPARE(hit.value("total").toInt(), 14);
        QCOMPARE(fight.rollDice("2d6-1").value("total").toInt(), 5);
        QVERIFY(!fight.rollDice("d6; rm -rf").value("ok").toBool());
    }

    void encounterRunsTheFight() {
        Table table;
        Backend backend(table.store(), table.helper());
        Encounter &fight = *backend.encounter();
        fight.setRoller([](int sides) { return sides == 20 ? 10 : 3; });   // d20 10, any other die 3
        auto keyOf = [&](const QString &name) {
            for (const QVariant &v : fight.rows())
                if (v.toMap().value("name").toString() == name)
                    return v.toMap().value("key").toString();
            return QString();
        };
        auto names = [&] {
            QStringList out;
            for (const QVariant &v : fight.rows())
                out << v.toMap().value("name").toString();
            return out;
        };

        fight.addParty();
        QCOMPARE(names(), QStringList({"Hollis", "Mira", "Tove"}));
        fight.addParty();                       // nobody twice
        QCOMPARE(fight.rows().size(), 3);

        // Three goblins with rolled hit points, numbered; one more carries on.
        QCOMPARE(fight.addMonster({{"name", "Goblin"}, {"count", 3}, {"hp", "2d6"}, {"ac", 15}, {"init", 2}}), QString());
        QCOMPARE(fight.addMonster({{"name", "Goblin"}, {"hp", "7"}, {"init", 2}}), QString());
        QCOMPARE(fight.addMonster({{"name", "Ogre"}, {"hp", "lots"}}), QString("hp"));
        QCOMPARE(fight.addMonster({{"name", " "}, {"hp", "7"}}), QString("name"));
        QVERIFY(names().contains("Goblin 1") && names().contains("Goblin 4"));
        QCOMPARE(fight.rows().size(), 7);
        const QVariantMap goblin = fight.rows().at(names().indexOf("Goblin 2")).toMap();
        QCOMPARE(goblin.value("hp").toMap().value("max").toInt(), 6);   // 2d6 rolled as 3 + 3
        QCOMPARE(goblin.value("ac").toInt(), 15);

        // The players' own rolls, then the rest rolled: d20 (10) plus the bonus.
        QVERIFY(fight.setInitiative(keyOf("Mira"), "18"));
        QVERIFY(!fight.setInitiative(keyOf("Mira"), "high"));
        QVERIFY(fight.setInitiative(keyOf("Hollis"), "4"));
        fight.start();
        QCOMPARE(fight.round(), 1);
        QCOMPARE(names().first(), QString("Mira"));
        QCOMPARE(names().last(), QString("Hollis"));
        QCOMPARE(fight.turn(), keyOf("Mira"));
        QCOMPARE(fight.rows().at(names().indexOf("Goblin 1")).toMap().value("init").toInt(), 12);

        // A goblin at 0 hit points loses its turns; the round goes on at the top.
        QVERIFY(fight.changeHp(keyOf("Goblin 1"), "20"));
        QVERIFY(fight.rows().at(names().indexOf("Goblin 1")).toMap().value("down").toBool());
        fight.next();
        const QString second = fight.turn();
        QVERIFY(second != keyOf("Goblin 1") && second != keyOf("Mira"));
        for (int i = 0; i < 5; ++i)
            fight.next();
        QCOMPARE(fight.turn(), keyOf("Mira"));
        QCOMPARE(fight.round(), 2);
        fight.previous();
        QCOMPARE(fight.round(), 1);
        QCOMPARE(fight.turn(), keyOf("Hollis"));

        // The party's hit points and conditions are the characters' own.
        QVERIFY(fight.changeHp(keyOf("Hollis"), "5"));
        QCOMPARE(table.character("hollis").value("hp").toObject().value("current").toInt(), 25);
        fight.toggleCondition(keyOf("Hollis"), "prone");
        QCOMPARE(table.character("hollis").value("extras").toObject().value("table").toObject().value("conditions").toArray().first().toString(), QString("Prone"));
        QVERIFY(fight.rows().at(names().indexOf("Hollis")).toMap().value("conditions").toList().contains("Prone"));
        fight.toggleCondition(keyOf("Goblin 2"), "Poisoned");
        QVERIFY(fight.rows().at(names().indexOf("Goblin 2")).toMap().value("conditions").toList().contains("Poisoned"));
        fight.toggleCondition(keyOf("Goblin 2"), "Sleepy");    // not a condition
        QCOMPARE(fight.rows().at(names().indexOf("Goblin 2")).toMap().value("conditions").toList().size(), 1);

        // Removing whose turn it is passes the turn on.
        const QString hollis = keyOf("Hollis");
        fight.remove(hollis);
        QVERIFY(fight.turn() != hollis && !fight.turn().isEmpty());

        // The fight is kept: a new window finds it as it was.
        {
            Backend again(table.store(), table.helper());
            QCOMPARE(again.encounter()->rows().size(), 6);
            QCOMPARE(again.encounter()->round(), fight.round());
            QCOMPARE(again.encounter()->turn(), fight.turn());
        }

        // Ending it sends the monsters away and clears initiative.
        fight.end();
        QCOMPARE(names(), QStringList({"Mira", "Tove"}));
        QVERIFY(fight.rows().first().toMap().value("init").isNull());
        QCOMPARE(fight.round(), 0);
        QVERIFY(!fight.hasMonsters());
        // And goes in the session log.
        const QVariantList logged = backend.sessionLog()->sessions().first().toMap().value("entries").toList();
        const QVariantMap fought = logged.last().toMap();
        QCOMPARE(fought.value("kind").toString(), QString("fight"));
        QVERIFY2(fought.value("monsters").toString().startsWith("Goblin ×"), qPrintable(fought.value("monsters").toString()));
        QVERIFY(fought.value("rounds").toInt() >= 1);

        QCOMPARE(Encounter::rollHp("2d8+4", [](int) { return 1; }), 6);
        QCOMPARE(Encounter::rollHp("1d4-9", [](int) { return 1; }), 1);
        QCOMPARE(Encounter::rollHp("0", [](int) { return 1; }), -1);
        QCOMPARE(Encounter::rollHp("d6", [](int) { return 1; }), -1);
    }

    void partyPageServesTheDm() {
        Window w;
        QVERIFY(QTest::qWaitForWindowExposed(w.window));
        w.window->resize(1200, 860);
        Encounter &fight = *w.backend.encounter();
        fight.setRoller([](int sides) { return sides == 20 ? 11 : 2; });
        QTest::keyClick(w.window, Qt::Key_P);
        QTRY_COMPARE(fight.rows().size(), 3);
        QCOMPARE(fight.addMonster({{"name", "Goblin"}, {"count", 2}, {"hp", "7"}, {"ac", 15}, {"init", 2},
                                   {"ref", "srd_goblin"}}), QString());
        // The page fetches the goblins' stat block by itself.
        QTRY_VERIFY(fight.blocks().contains("srd_goblin"));

        // Down to a goblin: the panel shows its stat block, and its attack rolls.
        auto *details = w.window->findChild<QQuickItem *>("partyDetails");
        QVERIFY(details);
        int goblinAt = 0;
        for (int i = 0; i < fight.rows().size(); ++i)
            if (fight.rows().at(i).toMap().value("name") == "Goblin 1")
                goblinAt = i;
        for (int i = 0; i < goblinAt; ++i)
            QTest::keyClick(w.window, Qt::Key_Down);
        QTRY_COMPARE(details->property("r").toMap().value("name").toString(), QString("Goblin 1"));
        QVERIFY(details->property("block").toMap().contains("actions"));
        QVERIFY(QMetaObject::invokeMethod(details, "rollAttack", Q_ARG(QVariant, details->property("block").toMap().value("actions").toList().first())));
        QCOMPARE(details->property("lastRoll").toMap().value("text").toString(), QString("Scimitar: 15 to hit (d20 11 +4)"));

        // Z: what the goblin concentrates on, typed into the panel.
        QTest::keyClick(w.window, Qt::Key_Z);
        w.type("Hex");
        QTest::keyClick(w.window, Qt::Key_Return);
        QTRY_COMPARE(fight.rows().at(goblinAt).toMap().value("concentration").toString(), QString("Hex"));

        // D: everyone makes a Dexterity save against DC 13.
        QTest::keyClick(w.window, Qt::Key_D);
        auto *dialog = w.window->findChild<QObject *>("groupRollDialog");
        QTRY_VERIFY(dialog->property("opened").toBool());
        w.window->findChild<QObject *>("groupWhat")->setProperty("currentIndex", 1);
        w.window->findChild<QObject *>("groupDc")->setProperty("text", "13");
        dialog->setProperty("who", "everyone");
        QVERIFY(QMetaObject::invokeMethod(dialog, "roll"));
        QCOMPARE(fight.group().value("what").toString(), QString("save:dex"));
        QCOMPARE(fight.group().value("results").toList().size(), 5);
        QCOMPARE(fight.group().value("dc").toInt(), 13);
        QTest::keyClick(w.window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());

        // U: the rules, filtered as one types.
        QTest::keyClick(w.window, Qt::Key_U);
        auto *rules = w.window->findChild<QObject *>("rulesReference");
        QTRY_VERIFY(rules->property("opened").toBool());
        w.type("cover");
        QTRY_COMPARE(rules->property("sections").toList().size(), 1);
        QCOMPARE(rules->property("sections").toList().first().toMap().value("rows").toList().size(), 3);
        QTest::keyClick(w.window, Qt::Key_Escape);
        QTRY_VERIFY(!rules->property("visible").toBool());
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    void partyPageRunsTheFightFromTheKeyboard() {
        Window w;
        QVERIFY(QTest::qWaitForWindowExposed(w.window));
        Encounter &fight = *w.backend.encounter();
        QTest::keyClick(w.window, Qt::Key_P);
        QTRY_COMPARE(w.window->property("view").toString(), QString("party"));
        QTRY_COMPARE(fight.rows().size(), 3);                    // the party joins

        // A opens the monster picker; one typed by hand is added with Enter.
        QTest::keyClick(w.window, Qt::Key_A);
        auto *picker = w.window->findChild<QObject *>("monsterPicker");
        QTRY_VERIFY(picker->property("opened").toBool());
        w.type("Ogre");
        w.window->findChild<QObject *>("monsterHp")->setProperty("text", "59");
        w.window->findChild<QObject *>("monsterAc")->setProperty("text", "11");
        QTest::keyClick(w.window, Qt::Key_Return);
        QTRY_VERIFY(!picker->property("visible").toBool());     // closed, its fade over
        QCOMPARE(fight.rows().size(), 4);
        QVERIFY(fight.hasMonsters());

        // Enter types the highlighted one's initiative and goes on to the next.
        QTest::keyClick(w.window, Qt::Key_Return);
        w.type("15");
        QTest::keyClick(w.window, Qt::Key_Return);
        QTRY_COMPARE(fight.rows().first().toMap().value("init").toInt(), 15);
        QTest::keyClick(w.window, Qt::Key_Escape);

        // Space rolls the rest and starts; again, the next turn.
        QTest::keyClick(w.window, Qt::Key_Space);
        QTRY_COMPARE(fight.round(), 1);
        for (const QVariant &v : fight.rows())
            QVERIFY(!v.toMap().value("init").isNull());
        const QString first = fight.turn();
        QTest::keyClick(w.window, Qt::Key_Space);
        QVERIFY(fight.turn() != first);
        QTest::keyClick(w.window, Qt::Key_Space, Qt::ShiftModifier);
        QCOMPARE(fight.turn(), first);

        // H damages whoever is highlighted: ↑ ↓ to the ogre.
        auto ogreAt = [&] {
            for (int i = 0; i < fight.rows().size(); ++i)
                if (fight.rows().at(i).toMap().value("name") == "Ogre")
                    return i;
            return -1;
        };
        auto *page = w.window->findChild<QObject *>("partyView");
        for (int i = 0; i < 6; ++i)
            QTest::keyClick(w.window, Qt::Key_Up);
        for (int i = 0; i < ogreAt(); ++i)
            QTest::keyClick(w.window, Qt::Key_Down);
        QCOMPARE(page->property("selected").toInt(), ogreAt());
        QTest::keyClick(w.window, Qt::Key_H);
        w.type("3");
        QTest::keyClick(w.window, Qt::Key_Return);
        QTRY_COMPARE(fight.rows().at(ogreAt()).toMap().value("hp").toMap().value("current").toInt(), 56);
        QTest::keyClick(w.window, Qt::Key_Escape);

        // P goes back to the character, and the fight is still there.
        QTest::keyClick(w.window, Qt::Key_P);
        QTRY_COMPARE(w.window->property("view").toString(), QString("overview"));
        QCOMPARE(fight.round(), 1);
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join("\n")));
    }

    void picturesAreCopiedAndCropped() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.selectId("hollis");
        // A tall picture: red on top (the head), blue below.
        QTemporaryDir outside;
        QImage tall(400, 600, QImage::Format_RGB32);
        tall.fill(Qt::blue);
        for (int y = 0; y < 300; ++y)
            for (int x = 0; x < 400; ++x)
                tall.setPixel(x, y, qRgb(255, 0, 0));
        const QString source = outside.filePath("portrait.jpeg");
        QVERIFY(tall.save(source, "JPEG", 95));
        QVERIFY(backend.setPicture("portrait", QUrl::fromLocalFile(source)));
        QVERIFY(QFileInfo::exists(source));  // the user's file stays

        auto picture = [&] { return table.character("hollis").value("build").toObject().value("picture").toObject(); };
        const QString portrait = picture().value("portrait").toString();
        QVERIFY(portrait.startsWith("pictures/hollis-portrait-") && portrait.endsWith(".jpg"));
        QVERIFY(picture().value("token").toString().endsWith(".png"));
        QCOMPARE(picture().value("crop").toObject().value("y").toDouble(), 0.4);
        const QString token = picture().value("token").toString();
        const QString folder = QFileInfo(table.store()).absolutePath() + "/";
        QImage small(folder + token);
        QCOMPARE(small.size(), QSize(320, 320));
        QCOMPARE(qAlpha(small.pixel(0, 0)), 0);       // round: the corners are clear
        QCOMPARE(qAlpha(small.pixel(160, 160)), 255);
        // The list entry carries file URLs.
        const QVariantMap shown = backend.character().value("pictures").toMap();
        QCOMPARE(shown.value("token").toString(), QUrl::fromLocalFile(folder + token).toString());

        // Moving the crop to the top makes the token red, and the old one goes.
        backend.setPortraitCrop(0.5, 0.0, 0.5);
        const QString moved = picture().value("token").toString();
        QVERIFY(moved != token);
        QVERIFY(!QFileInfo::exists(folder + token));
        QCOMPARE(QColor(QImage(folder + moved).pixel(160, 160)).red() > 200, true);
        backend.setPortraitCrop(0.5, 1.0, 0.5);
        QCOMPARE(QColor(QImage(folder + picture().value("token").toString()).pixel(160, 160)).blue() > 200, true);

        // A full picture alongside keeps the portrait's token.
        const QString kept = picture().value("token").toString();
        QVERIFY(backend.setPicture("full", QUrl::fromLocalFile(source)));
        QCOMPARE(picture().value("token").toString(), kept);
        QVERIFY(picture().value("full").toString().startsWith("pictures/hollis-full-"));
        // Without the portrait, the token comes from the full picture.
        backend.removePicture("portrait");
        QVERIFY(!QFileInfo::exists(folder + portrait));
        QVERIFY(!QFileInfo::exists(folder + kept));
        QVERIFY(!picture().value("token").toString().isEmpty());
        QCOMPARE(picture().value("crop").toObject().value("y").toDouble(), 0.2);
        backend.removePicture("full");
        QVERIFY(!table.character("hollis").value("build").toObject().contains("picture"));
        QCOMPARE(QDir(folder + "pictures").entryList(QDir::Files).size(), 0);

        // Not a picture, whatever its name: refused, nothing copied.
        const QString fake = outside.filePath("fake.jpg");
        write(fake, "not an image");
        QVERIFY(!backend.setPicture("portrait", QUrl::fromLocalFile(fake)));
        QCOMPARE(QDir(folder + "pictures").entryList(QDir::Files).size(), 0);
        // A path edited by hand to point elsewhere is never shown or removed.
        QVERIFY(backend.picturesOf(QVariantMap{{"id", "hollis"},
                                               {"build", QVariantMap{{"picture", QVariantMap{{"full", "../characters.json"}}}}}})
                    .value("full").isNull());
    }

    void picturePromptsSayWhatTheAppKnows() {
        const QVariantMap appearance{{"species", "Giff"}, {"gender", "Male"}, {"age", "44"}, {"height", "Tall"},
                                     {"weight", "750"}, {"skin", "Grey"}};
        QVariantMap c{{"name", "Brannoc"}, {"className", "Fighter"}, {"sheetLevel", 3}, {"level", 3},
                      {"subclass", QVariantMap{{"name", "Gunslinger"}}},
                      {"equipment", QVariantMap{{"armor", QVariantMap{{"name", "Studded Leather Armor"}}},
                                                {"weapons", QVariantList{QVariantMap{{"name", "Musket"}}, QVariantMap{{"name", "Pistol"}}}}}}};
        const QString portrait = Backend::picturePrompt(c, appearance, false);
        QVERIFY(portrait.startsWith("Brannoc, a male Giff (a hippopotamus-headed humanoid) fighter (Gunslinger), aged 44."));
        QVERIFY(portrait.contains("Looks: height: Tall; weight: 750 lb; skin: Grey."));
        QVERIFY(portrait.contains("Wearing studded leather armor. Armed with musket, pistol."));
        QVERIFY(portrait.contains("Head-and-shoulders portrait"));
        QVERIFY(portrait.endsWith(Backend::defaultPictureStyle() + "."));
        // The user's own notes and style; a full picture says so.
        c["build"] = QVariantMap{{"picture", QVariantMap{{"notes", "Lost his left arm to a basilisk"}, {"style", "Ink sketch."}}}};
        const QString full = Backend::picturePrompt(c, appearance, true);
        QVERIFY(full.contains("Lost his left arm to a basilisk. Full-body picture from head to toe"));
        QVERIFY(full.endsWith("Ink sketch."));
        // Nothing known but a name still makes a prompt.
        QVERIFY(Backend::picturePrompt(QVariantMap{{"name", "Ysolde"}}, {}, false).startsWith("Ysolde, a fantasy adventurer."));
        // A built character's species comes from the build, with an article that fits.
        QVariantMap built{{"name", "Wren"}, {"className", "Wizard"}, {"build", QVariantMap{{"species", "Elf"}}}};
        QVERIFY(Backend::picturePrompt(built, {}, false).startsWith("Wren, an Elf wizard."));
    }

    void builderAssignsScoresByTheRules() {
        Table table;
        Backend backend(table.store(), table.helper());
        Builder builder(&backend);
        builder.start();
        QVERIFY(!builder.canGoOn());
        builder.set("name", "Ysolde\nMarr");
        builder.set("className", "Fighter");
        QCOMPARE(builder.draft().value("name").toString(), QString("Ysolde Marr"));
        QVERIFY(builder.canGoOn());

        // The standard array swaps: raising Dexterity's 14 trades with the 15.
        builder.changeScore("dex", 1);
        QCOMPARE(builder.scores().value("dex").toMap().value("base").toInt(), 15);
        QCOMPARE(builder.scores().value("str").toMap().value("base").toInt(), 14);
        builder.changeScore("str", 1);
        QCOMPARE(builder.scores().value("str").toMap().value("base").toInt(), 15);

        // Point buy: 27 points, scores 8 to 15.
        builder.set("method", "pointbuy");
        QCOMPARE(builder.pointsLeft(), 27);
        for (int i = 0; i < 9; ++i)
            builder.changeScore("str", 1);
        QCOMPARE(builder.scores().value("str").toMap().value("base").toInt(), 15);
        QCOMPARE(builder.pointsLeft(), 18);
        for (const char *a : {"dex", "con"})
            for (int i = 0; i < 7; ++i)
                builder.changeScore(a, 1);
        QCOMPARE(builder.pointsLeft(), 0);
        builder.changeScore("int", 1);
        QCOMPARE(builder.scores().value("int").toMap().value("base").toInt(), 8);

        // Scores rolled with the table's own dice, typed in: from 10, kept
        // within 3 to 18, nudged by one; typing is only for these.
        builder.set("method", "manual");
        QCOMPARE(builder.scores().value("str").toMap().value("base").toInt(), 10);
        builder.setScore("str", "17");
        builder.setScore("dex", "25");
        builder.setScore("con", "1");
        builder.setScore("int", "ten");
        builder.changeScore("wis", 1);
        builder.changeScore("cha", -1);
        QVariantList typed;
        for (const char *a : {"str", "dex", "con", "int", "wis", "cha"})
            typed << builder.scores().value(a).toMap().value("base").toInt();
        QCOMPARE(typed, (QVariantList{17, 18, 3, 10, 11, 9}));
        QVERIFY(builder.canGoOn());
        builder.set("method", "array");
        builder.setScore("str", "4");
        QCOMPARE(builder.scores().value("str").toMap().value("base").toInt(), 15);

        // Up to three rolls, each replacing the last; a fourth isn't had.
        QCOMPARE(builder.rollsLeft(), 3);
        QVariantList rolled;
        for (int n = 1; n <= 3; ++n) {
            builder.roll();
            rolled = builder.draft().value("rolled").toList();
            QCOMPARE(rolled.size(), 6);
            for (const QVariant &r : rolled)
                QVERIFY(r.toInt() >= 3 && r.toInt() <= 18);
            QCOMPARE(builder.rollsLeft(), 3 - n);
        }
        builder.roll();
        QCOMPARE(builder.draft().value("rolled").toList(), rolled);

        // Raising a score gives it the next higher number, past any equal
        // to it: a tie never swallows the press.
        auto baseOf = [&](const QString &a) { return builder.scores().value(a).toMap().value("base").toInt(); };
        for (const QString &a : {QString("str"), QString("dex"), QString("con"), QString("int"), QString("wis"), QString("cha")}) {
            const int mine = baseOf(a);
            int next = 0;
            for (const QVariant &r : rolled)
                if (r.toInt() > mine && (next == 0 || r.toInt() < next))
                    next = r.toInt();
            builder.changeScore(a, 1);
            QCOMPARE(baseOf(a), next ? next : mine);
        }
        QTRY_VERIFY(backend.loading().isEmpty());
    }

    void builderFollowsTheBackgroundAndSpecies() {
        Table table;
        Backend backend(table.store(), table.helper());
        Builder builder(&backend);
        builder.start();
        builder.set("name", "Ysolde");
        builder.set("className", "Fighter");
        builder.set("species", "Dwarf");
        builder.set("background", "Soldier");
        QVERIFY(builder.steps().contains("bonuses"));
        // 2024: +2 and +1, or +1 three times, among the background's three.
        builder.changeBonus("int", 1);
        QVERIFY(builder.bonusRule().value("chosen").toMap().isEmpty());
        builder.changeBonus("str", 1);
        builder.changeBonus("str", 1);
        QVERIFY(!builder.bonusRule().value("valid").toBool());
        builder.changeBonus("con", 1);
        QVERIFY(builder.bonusRule().value("valid").toBool());
        builder.changeBonus("dex", 1);  // a fourth point is one too many
        QCOMPARE(builder.bonusRule().value("chosen").toMap().value("dex").toInt(), 0);
        QCOMPARE(builder.scores().value("str").toMap().value("score").toInt(), 17);
        // A dwarf gets a hit point a level: d10 + CON +2 (13 + 1) + 1.
        QCOMPARE(builder.hp(), 10 + 2 + 1);

        // Two of the fighter's skills; the soldier's are already known.
        const QVariantMap rule = builder.skillRule();
        QCOMPARE(rule.value("fixed").toStringList(), QStringList({"athletics", "intimidation"}));
        QVERIFY(!rule.value("classList").toStringList().contains("athletics"));
        builder.toggleSkill("perception");
        builder.toggleSkill("arcana");  // not a fighter's
        builder.toggleSkill("survival");
        builder.toggleSkill("history");  // one too many
        QCOMPARE(builder.skillRule().value("chosen").toStringList(), QStringList({"perception", "survival"}));

        // 2014: the species brings the bonuses; a half-elf picks two more.
        builder.set("rules", "2014");
        builder.set("species", "Half-Elf");
        QCOMPARE(builder.bonusRule().value("fixed").toMap().value("cha").toInt(), 2);
        QVERIFY(!builder.bonusRule().value("allowed").toStringList().contains("cha"));
        builder.set("species", "Dwarf (Hill)");
        QVERIFY(builder.bonusRule().value("patterns").toList().isEmpty());
        QCOMPARE(builder.scores().value("con").toMap().value("bonus").toInt(), 2);
        QTRY_VERIFY(backend.loading().isEmpty());
    }

    void featsAndHandAddedBonusesCount() {
        QJsonObject c{{"className", "Fighter"}, {"level", 4}, {"rules", "2014"},
                      {"build", QJsonObject{{"abilities", QJsonObject{{"str", 16}, {"dex", 16}, {"con", 14}, {"wis", 12}}},
                                            {"speed", 30}, {"saves", QJsonArray{"str", "con"}},
                                            {"skills", QJsonArray{"athletics"}}}},
                      {"feats", QJsonArray{"Mobile", "Observant", "Resilient (Wisdom)", "Medium Armor Master"}},
                      {"equipment", QJsonObject{{"armor", QJsonObject{{"name", "Half Plate Armor"}, {"magic", 0}}},
                                                {"weapons", QJsonArray{QJsonObject{{"name", "Longsword"}, {"magic", 0}}}}}}};
        QJsonObject d = Character::derive(c);
        QCOMPARE(d.value("speed").toString(), QString("40 ft."));
        QCOMPARE(d.value("passive").toInt(), 10 + 1 + 5);
        // Resilient: Wisdom's save is proficient, +1 and +2.
        QCOMPARE(d.value("saves").toObject().value("wis").toObject().value("value").toInt(), 3);
        // Medium Armor Master lets Dexterity add +3 in half plate.
        QCOMPARE(d.value("ac").toInt(), 15 + 3);

        c["extras"] = QJsonObject{
            {"bonuses", QJsonObject{{"attack", 1}, {"damage", 2}, {"speed", -5}, {"saves", 1}, {"initiative", 2}}},
            {"profs", QJsonArray{QJsonObject{{"type", "skill"}, {"name", "stealth"}},
                                 QJsonObject{{"type", "expertise"}, {"name", "athletics"}},
                                 QJsonObject{{"type", "language"}, {"name", "Giant"}}}},
            {"traits", QJsonArray{"Giff: Firearms Mastery"}}};
        d = Character::derive(c);
        QCOMPARE(d.value("speed").toString(), QString("35 ft."));
        QCOMPARE(d.value("initiative").toInt(), 3 + 2);
        QCOMPARE(d.value("saves").toObject().value("str").toObject().value("value").toInt(), 3 + 2 + 1);
        QCOMPARE(d.value("skills").toObject().value("stealth").toObject().value("value").toInt(), 3 + 2);
        QCOMPARE(d.value("skills").toObject().value("athletics").toObject().value("value").toInt(), 3 + 4);
        const QJsonObject sword = d.value("attacks").toArray()[0].toObject();
        QCOMPARE(sword.value("bonus").toString(), QString("+6"));
        QCOMPARE(sword.value("damage").toString(), QString("1d8+5 slashing"));
        QVERIFY(d.value("features").toString().contains("* Giff: Firearms Mastery"));
        QVERIFY(d.value("proficiencies").toString().contains("Giant"));

        // A sheet's own saves already count what's written on it.
        QJsonObject sheet{{"className", "Fighter"}, {"level", 3}, {"pdf", "/sheets/x.pdf"},
                          {"stats", QJsonObject{{"saves", QJsonObject{{"str", QJsonObject{{"prof", 1}}}}},
                                                {"abilities", QJsonObject{{"str", QJsonObject{{"score", 16}}}}}}},
                          {"extras", QJsonObject{{"bonuses", QJsonObject{{"saves", 3}, {"attack", 1}}}}}};
        QCOMPARE(Character::derive(sheet).value("saves").toObject().value("str").toObject().value("value").toInt(), 5);

        // Heavily Armored ends the warning about untrained armor.
        QJsonObject wizard{{"className", "Wizard"}, {"level", 1},
                           {"build", QJsonObject{{"abilities", QJsonObject{{"str", 15}}}}},
                           {"equipment", QJsonObject{{"armor", QJsonObject{{"name", "Chain Mail"}}}}}};
        QVERIFY(Character::derive(wizard).value("warnings").toArray().contains("armor-untrained"));
        wizard["feats"] = QJsonArray{"Heavily Armored"};
        QVERIFY(!Character::derive(wizard).value("warnings").toArray().contains("armor-untrained"));
        QCOMPARE(Character::hpPerLevelOfFeat("Tough", "2024"), 2);
    }
    void extrasAreSavedAndToughCounts() {
        Table table;
        Backend backend(table.store(), table.helper());
        Builder builder(&backend);
        builder.start();
        builder.set("name", "Brannoc");
        builder.set("className", "Fighter");
        builder.set("rules", "2014");
        builder.set("species", "custom");
        builder.set("speciesName", "Giff");
        builder.set("background", "Soldier");
        builder.toggleSkill("perception");
        builder.toggleSkill("survival");
        const QString id = builder.create();
        QVERIFY(!id.isEmpty());
        const int hp = table.character(id).value("hp").toObject().value("max").toInt();

        backend.addExtra({{"kind", "feat"}, {"name", "Tough"}});
        QCOMPARE(table.character(id).value("hp").toObject().value("max").toInt(), hp + 2);
        backend.addExtra({{"kind", "trait"}, {"name", "Firearms Mastery"}});
        backend.addExtra({{"kind", "trait"}, {"name", "Firearms Mastery"}});  // once is enough
        backend.addExtra({{"kind", "skill"}, {"name", "stealth"}});
        backend.addExtra({{"kind", "skill"}, {"name", "not-a-skill"}});
        backend.addExtra({{"kind", "weapon"}, {"name", "firearms"}});
        backend.changeBonus("speed", 1);
        backend.changeBonus("hp", 3);
        QJsonObject c = table.character(id);
        QCOMPARE(c.value("extras").toObject().value("traits").toArray(), QJsonArray({"Firearms Mastery"}));
        QCOMPARE(c.value("extras").toObject().value("profs").toArray().size(), 2);
        QCOMPARE(c.value("extras").toObject().value("bonuses").toObject().value("speed").toInt(), 5);
        QCOMPARE(c.value("hp").toObject().value("max").toInt(), hp + 5);
        QCOMPARE(backend.derived().value("speed").toString(), QString("35 ft."));

        backend.removeExtra("feat", 0);
        QCOMPARE(table.character(id).value("hp").toObject().value("max").toInt(), hp + 3);
        backend.removeExtra("trait", 0);
        QVERIFY(table.character(id).value("extras").toObject().value("traits").toArray().isEmpty());
        backend.changeBonus("speed", -1);
        QVERIFY(!table.character(id).value("extras").toObject().value("bonuses").toObject().contains("speed"));

        // A sheet's hit points stay the sheet's.
        backend.selectId("hollis");
        backend.changeBonus("hp", 3);
        QCOMPARE(table.character("hollis").value("hp").toObject().value("max").toInt(), 36);
        QCOMPARE(table.character("hollis").value("custom").toString(), QString("keep"));
        QTRY_VERIFY(backend.loading().isEmpty());
    }
    void aWeaponCanBeMasteredInTheApp() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.selectId("hollis");  // a 2024 fighter
        backend.addEquipment({{"kind", "weapon"}, {"name", "Longsword"}});
        backend.addEquipment({{"kind", "weapon"}, {"name", "Shotgun"}});
        // No masteries chosen: each weapon shows its own, as before.
        QVariantList attacks = backend.derived().value("attacks").toList();
        QCOMPARE(attacks[0].toMap().value("mastery").toString(), QString("Sap"));
        QCOMPARE(attacks[1].toMap().value("mastery").toString(), QString("Push"));
        QVERIFY(attacks[1].toMap().value("masteryText").toString().contains("push it up to 10 feet"));
        // Mastering the shotgun: only it shows one now.
        backend.changeEquipment("weapon", 1, "mastery");
        const QJsonArray chosen = table.character("hollis").value("build").toObject().value("masteries").toArray();
        QCOMPARE(chosen.size(), 1);
        QCOMPARE(chosen[0].toObject().value("weapon").toString(), QString("Shotgun"));
        attacks = backend.derived().value("attacks").toList();
        QVERIFY(!attacks[0].toMap().contains("mastery"));
        QCOMPARE(attacks[1].toMap().value("mastery").toString(), QString("Push"));
        // Put down, still mastered: no attack, but listed to carry again.
        backend.changeEquipment("weapon", 1, "remove");
        QCOMPARE(backend.derived().value("attacks").toList().size(), 2);
        QCOMPARE(backend.derived().value("masteredNotCarried").toList().value(0).toMap().value("name").toString(), QString("Shotgun"));
        backend.addEquipment({{"kind", "weapon"}, {"name", "Shotgun"}});
        QVERIFY(!table.character("hollis").value("equipment").toObject().contains("dropped"));
        QCOMPARE(backend.derived().value("attacks").toList().size(), 3);
        // Again: no longer mastered.
        backend.changeEquipment("weapon", 1, "mastery");
        QVERIFY(!table.character("hollis").value("build").toObject().contains("masteries"));
        QTRY_VERIFY(backend.loading().isEmpty());
    }

    void writingTheSheetCarriesWhatWasAddedHere() {
        Table table;
        QVERIFY(write(table.store(), QByteArray(kStore).replace("/sheets/hollis.pdf", "Hollis.pdf")));
        QVERIFY(write(table.dir.filePath("Hollis.pdf"), "%PDF"));
        Backend backend(table.store(), table.helper());
        backend.selectId("hollis");
        backend.addExtra({{"kind", "skill"}, {"name", "stealth"}});
        backend.addExtra({{"kind", "language"}, {"name", "Elvish"}});
        backend.addExtra({{"kind", "feat"}, {"name", "Tough"}});
        backend.addExtra({{"kind", "trait"}, {"name", "Lucky Coin"}});
        backend.writeEquipment();
        QTRY_VERIFY(table.calls().contains("apply "));
        QTRY_VERIFY(backend.loading().isEmpty());
        const QString call = table.calls().split('\n').filter("apply ").value(0);
        const QJsonObject values = QJsonDocument::fromJson(call.section("--values ", 1).toUtf8()).object();
        const QJsonObject added = values.value("added").toObject();
        QCOMPARE(added.value("skills").toArray(), QJsonArray{"stealth"});
        QCOMPARE(added.value("profs").toArray()[0].toObject().value("name").toString(), QString("Elvish"));
        QCOMPARE(added.value("feats").toArray()[0].toObject().value("hpPerLevel").toInt(), 2);
        QCOMPARE(added.value("traits").toArray()[0].toObject().value("name").toString(), QString("Lucky Coin"));
        QCOMPARE(added.value("prof").toInt(), 2);
    }

    void oldSheetsAreReadAgainForMasteries() {
        Table table;
        QVERIFY(write(table.store(), QByteArray(kStore).replace("/sheets/hollis.pdf", "Hollis.pdf")));
        QVERIFY(write(table.dir.filePath("Hollis.pdf"), "%PDF"));
        Backend backend(table.store(), table.helper());
        backend.refreshOldStats();
        QTRY_VERIFY(table.character("hollis").value("stats").toObject().contains("masteries"));
        QTRY_VERIFY(table.character("hollis").value("stats").toObject().contains("ignoresLoading"));
        QVERIFY(table.calls().contains("stats " + table.dir.filePath("Hollis.pdf")));
        QTRY_VERIFY(backend.loading().isEmpty());
        // Read once: the next start leaves it alone.
        const int before = table.calls().count("stats ");
        backend.refreshOldStats();
        QTest::qWait(200);
        QCOMPARE(table.calls().count("stats "), before);
    }

    void theFolderCanMoveToAnotherComputer() {
        Table table;
        // A sheet in the list's folder, saved as the other computer left it.
        QVERIFY(write(table.store(), QByteArray(kStore).replace("/sheets/hollis.pdf", "Hollis.pdf")));
        Backend backend(table.store(), table.helper());
        backend.selectId("hollis");
        QCOMPARE(backend.character().value("pdf").toString(), table.dir.filePath("Hollis.pdf"));
        backend.changeBonus("initiative", 1);
        QCOMPARE(table.character("hollis").value("pdf").toString(), QString("Hollis.pdf"));
        // A sheet elsewhere keeps its whole path; one that climbs out is refused.
        QVERIFY(write(table.store(), QByteArray(kStore).replace("/sheets/hollis.pdf", "../escape.pdf")));
        Backend again(table.store(), table.helper());
        again.selectId("hollis");
        QCOMPARE(again.character().value("pdf").toString(), QString());
    }
    void tableRulesMatchThePlugin() {
        QCOMPARE(Backend::applyXpInput("300", 1000).value("xp").toInt(), 1300);
        QCOMPARE(Backend::applyXpInput("-50", 1000).value("xp").toInt(), 950);
        QCOMPARE(Backend::applyXpInput("=6,500", 1000).value("xp").toInt(), 6500);
        QCOMPARE(Backend::applyXpInput("-5000", 1000).value("xp").toInt(), 0);
        QVERIFY(!Backend::applyXpInput("lots", 1000).value("ok").toBool());
        QCOMPARE(Backend::applyLevelInput("+1", 3).value("level").toInt(), 4);
        QCOMPARE(Backend::applyLevelInput("25", 3).value("level").toInt(), 20);
        const QVariantMap hp{{"max", 36}, {"current", 30}, {"temp", 5}};
        auto after = [&](const QString &text) { return Backend::applyHpInput(text, hp).value("hp").toMap(); };
        // Temporary hit points soak damage first.
        QCOMPARE(after("7").value("temp").toInt(), 0);
        QCOMPARE(after("7").value("current").toInt(), 28);
        QCOMPARE(after("+50").value("current").toInt(), 36);
        QCOMPARE(after("t3").value("temp").toInt(), 5);  // they don't stack
        QCOMPARE(after("=12").value("current").toInt(), 12);
        QCOMPARE(after("max 20").value("current").toInt(), 20);
        QCOMPARE(after("100").value("current").toInt(), 0);
        QVERIFY(!Backend::applyHpInput("heal", hp).value("ok").toBool());
    }
    void xpAndHitPointsReachTheSheet() {
        Table table;
        Backend backend(table.store(), table.helper());
        // A milestone level for a character with a sheet: due, so the
        // level-up writes it, not this.
        backend.selectId("hollis");
        QVERIFY(backend.giveXp("+1"));
        QCOMPARE(table.character("hollis").value("level").toInt(), 4);
        QVERIFY(backend.character().value("due").toBool());
        QVERIFY(!table.calls().contains("write /sheets/hollis.pdf"));
        QVERIFY(backend.giveXp("=3"));

        // Hit points: saved at once, written once they settle.
        QVERIFY(backend.changeHp("7"));
        QVERIFY(backend.changeHp("t4"));
        QCOMPARE(table.character("hollis").value("hp").toObject().value("current").toInt(), 23);
        QVERIFY(!backend.changeHp("ouch"));
        QTRY_VERIFY_WITH_TIMEOUT(table.calls().contains("write /sheets/hollis.pdf --level 3 --class Fighter --milestone "
                                                        "--hp-current 23 --hp-temp 4"),
                                 6000);
        // Two writes: level 3 again, no longer due, at once; then both hit
        // point changes as one.
        QCOMPARE(table.calls().count("write /sheets/hollis.pdf"), 2);
        QCOMPARE(table.calls().count("--hp-current"), 2);
        backend.longRest();
        QCOMPARE(table.character("hollis").value("hp").toObject().value("current").toInt(), 36);
        QCOMPARE(table.character("hollis").value("hp").toObject().value("temp").toInt(), 0);

        // XP for a character without a sheet is only saved.
        backend.selectId("tove");
        QVERIFY(backend.giveXp("1,700"));
        QCOMPARE(table.character("tove").value("xp").toInt(), 2700);
        QVERIFY(backend.character().value("due").toBool());
        QTRY_VERIFY(backend.loading().isEmpty());
        QVERIFY(!table.calls().contains("tove"));
    }
    void resourcesFollowClassLevelAndRules() {
        auto names = [](const QJsonObject &c) {
            QStringList out;
            for (const QJsonValue &v : Character::derive(c).value("resources").toArray())
                out << QStringLiteral("%1 %2 %3").arg(v.toObject().value("name").toString())
                           .arg(v.toObject().value("max").toInt()).arg(v.toObject().value("recharge").toString());
            return out;
        };
        QJsonObject fighter{{"className", "Fighter"}, {"rules", "2024"}, {"sheetLevel", 10}};
        QCOMPARE(names(fighter), QStringList({"Second Wind 4 shortOne", "Action Surge 1 short", "Indomitable 1 long"}));
        fighter["rules"] = "2014";
        fighter["sheetLevel"] = 1;
        QCOMPARE(names(fighter), QStringList({"Second Wind 1 short"}));
        // A bard's inspiration comes back on a short rest from level 5.
        QJsonObject bard{{"className", "Bard"}, {"sheetLevel", 4},
                         {"build", QJsonObject{{"abilities", QJsonObject{{"cha", 16}}}}}};
        QCOMPARE(names(bard), QStringList({"Bardic Inspiration 3 long"}));
        bard["sheetLevel"] = 5;
        QCOMPARE(names(bard), QStringList({"Bardic Inspiration 3 short"}));
        // A Gunslinger's Grit is their Wisdom modifier, at least 1.
        QJsonObject gunslinger{{"className", "Fighter"}, {"sheetLevel", 3}, {"subclass", QJsonObject{{"name", "Gunslinger"}}},
                               {"build", QJsonObject{{"abilities", QJsonObject{{"wis", 14}}}}}};
        QVERIFY(names(gunslinger).contains("Grit 2 short"));
        QCOMPARE(Character::derive(gunslinger).value("hitDiceLeft").toInt(), 3);
        QCOMPARE(Character::derive(gunslinger).value("hitDie").toInt(), 10);
    }
    void restsBringBackWhatTheRulesSay() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.selectId("hollis");  // a 2024 fighter at level 3, 30 of 36 hit points
        auto resource = [&](const QString &name) {
            for (const QVariant &v : backend.derived().value("resources").toList())
                if (v.toMap().value("name") == name)
                    return v.toMap();
            return QVariantMap();
        };
        backend.useResource("Second Wind");
        backend.useResource("Second Wind");
        backend.useResource("Second Wind");  // only two
        backend.useResource("Action Surge");
        QCOMPARE(resource("Second Wind").value("left").toInt(), 0);
        QCOMPARE(resource("Action Surge").value("left").toInt(), 0);
        // Kept where the bar plugin passes it through.
        QCOMPARE(table.character("hollis").value("extras").toObject().value("table").toObject()
                     .value("used").toObject().value("Second Wind").toInt(), 2);

        // A short rest with one die the player rolled a 4 on: Constitution
        // is +0 with no scores, so 4 back. One Second Wind and the Action
        // Surge return.
        backend.shortRest(1, 4);
        QCOMPARE(table.character("hollis").value("hp").toObject().value("current").toInt(), 34);
        QCOMPARE(backend.derived().value("hitDiceLeft").toInt(), 2);
        QCOMPARE(resource("Second Wind").value("left").toInt(), 1);
        QCOMPARE(resource("Action Surge").value("left").toInt(), 1);
        QCOMPARE(backend.notice().value("kind").toString(), QString("shortRest"));
        QCOMPARE(backend.notice().value("healed").toInt(), 2 + 2);
        // More dice than are left: only what's left, rolled here, healing no
        // more than the maximum.
        backend.shortRest(9);
        QCOMPARE(backend.derived().value("hitDiceLeft").toInt(), 0);
        QCOMPARE(backend.notice().value("dice").toInt(), 2);
        QCOMPARE(backend.notice().value("rolls").toList().size(), 2);
        QCOMPARE(table.character("hollis").value("hp").toObject().value("current").toInt(), 36);

        // A long rest in the 2024 rules: everything back.
        backend.useResource("Second Wind");
        backend.longRest();
        QCOMPARE(backend.derived().value("hitDiceLeft").toInt(), 3);
        QCOMPARE(resource("Second Wind").value("left").toInt(), 2);
        QCOMPARE(backend.notice().value("kind").toString(), QString("longRest"));

        // In the 2014 rules a long rest brings back half the hit dice.
        backend.selectId("tove");  // a 2014 rogue at level 3
        backend.shortRest(3, 9);
        QCOMPARE(backend.derived().value("hitDiceLeft").toInt(), 0);
        backend.longRest();
        QCOMPARE(backend.derived().value("hitDiceLeft").toInt(), 1);
    }
    void ownResourcesAreAddedAndRemoved() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.selectId("hollis");
        // Grit is known: its rule fills in the numbers.
        QCOMPARE(backend.knownResource("grit").value("recharge").toString(), QString("short"));
        QCOMPARE(backend.addResource("grit", 0, QString()), QString());
        QCOMPARE(backend.addResource("Luck", 3, "long"), QString());
        QCOMPARE(backend.addResource("luck", 2, "long"), QString("exists"));
        QCOMPARE(backend.addResource("Second Wind", 2, "long"), QString("exists"));
        QCOMPARE(backend.addResource("Whatever", 0, "long"), QString("max"));
        QStringList names;
        for (const QVariant &v : backend.derived().value("resources").toList())
            names << v.toMap().value("name").toString() + " " + v.toMap().value("max").toString();
        QCOMPARE(names, QStringList({"Second Wind 2", "Action Surge 1", "Grit 1", "Luck 3"}));
        backend.useResource("Luck");
        backend.removeResource("Luck");
        QCOMPARE(backend.derived().value("resources").toList().size(), 3);
        QVERIFY(!table.character("hollis").value("extras").toObject().value("table").toObject()
                     .value("used").toObject().contains("Luck"));
    }
    void aSheetIsCopiedInAndTheOriginalLeftAlone() {
        Table table;
        Backend backend(table.store(), table.helper());
        QTemporaryDir downloads;
        const QString original = downloads.filePath("Character Sheet.pdf");
        QVERIFY(write(original, "%PDF original"));
        backend.importPdf(original);
        QTRY_COMPARE(backend.character().value("name").toString(), QString("Wren Ashby"));
        const QJsonObject c = table.character("wren-ashby");
        // Kept by its place in the list's folder; level 3 on the sheet.
        QCOMPARE(c.value("pdf").toString(), QString("Wren Ashby.pdf"));
        QCOMPARE(c.value("sheetLevel").toInt(), 3);
        QCOMPARE(c.value("xp").toInt(), 900);
        QVERIFY(QFileInfo::exists(table.dir.filePath("Wren Ashby.pdf")));
        QCOMPARE(backend.notice().value("kind").toString(), QString("imported"));
        QVERIFY(backend.notice().value("copied").toBool());
        // Its hit points arrive from the sheet.
        QTRY_COMPARE(table.character("wren-ashby").value("hp").toObject().value("max").toInt(), 48);
        QVERIFY(table.calls().contains("stats " + table.dir.filePath("Wren Ashby.pdf")));
        // The original is read, never written.
        QFile file(original);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("%PDF original"));
        QVERIFY(!QFileInfo::exists(original + ".bak"));

        // The same sheet again: its own copy and id.
        backend.importPdf(original);
        QTRY_VERIFY(!table.character("wren-ashby-2").isEmpty());
        QCOMPARE(table.character("wren-ashby-2").value("pdf").toString(), QString("Wren Ashby 2.pdf"));
        // Not a PDF: refused before anything is read or copied.
        const QString text = downloads.filePath("notes.txt");
        QVERIFY(write(text, "hello"));
        backend.importPdf(text);
        QCOMPARE(backend.error(), QString("unreadable"));
        QTRY_VERIFY(backend.loading().isEmpty());
    }
    void builderLooksUpTheWiki() {
        Table table;
        Backend backend(table.store(), table.helper());
        Builder builder(&backend);
        builder.start();
        builder.set("name", "Brannoc");
        builder.set("rules", "2014");
        builder.set("className", "Fighter");
        builder.set("species", "custom");
        builder.set("speciesName", "Nothing");
        builder.lookup("species");
        QTRY_COMPARE(builder.lookups().value("species").toString(), QString("missing"));
        QVERIFY(backend.error().isEmpty());  // said beside the field instead

        builder.set("speciesName", "Giff");
        QVERIFY(builder.lookups().value("species").toString().isEmpty());
        builder.lookup("species");
        QTRY_COMPARE(builder.lookups().value("species").toString(), QString("found"));
        // The Giff raises any scores: +2 and +1, or +1 to three.
        QCOMPARE(builder.bonusRule().value("patterns").toList().size(), 2);
        builder.changeBonus("str", 1);
        builder.changeBonus("str", 1);
        builder.changeBonus("con", 1);

        builder.set("background", "custom");
        builder.set("backgroundName", "Haunted One");
        builder.lookup("background");
        QTRY_COMPARE(builder.lookups().value("background").toString(), QString("found"));
        // It names no skills, so two are the player's to pick.
        QCOMPARE(builder.skillRule().value("extraCount").toInt(), 2);
        builder.toggleSkill("athletics");
        builder.toggleSkill("perception");
        builder.toggleSkill("stealth");
        builder.toggleSkill("survival");
        const QString id = builder.create();
        QVERIFY(!id.isEmpty());

        const QJsonObject c = table.character(id);
        const QJsonObject build = c.value("build").toObject();
        QCOMPARE(build.value("species").toString(), QString("Giff"));
        QCOMPARE(build.value("background").toString(), QString("Haunted One"));
        QCOMPARE(build.value("weapons").toArray(), QJsonArray({"firearms"}));
        QVERIFY(build.value("carryLarger").toBool());
        QCOMPARE(build.value("languages").toString(), QString("Common; Two exotic"));
        QVERIFY(build.value("features").toArray().contains("Giff: Hippo Build"));
        QVERIFY(build.value("features").toArray().contains("Giff: 30 ft. swimming speed"));
        QCOMPARE(build.value("sources").toObject().value("species").toString(),
                 QString("https://dnd-5e.fandom.com/wiki/Giff_(Race)"));
        bool trinket = false;
        for (const QJsonValue &item : c.value("equipment").toObject().value("items").toArray())
            trinket = trinket || item.toObject().value("name").toString() == "Trinket";
        QVERIFY(trinket);
        QTRY_VERIFY(backend.loading().isEmpty());
    }
    void magicItemsComeFromTheCatalogs() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.selectId("tove");
        backend.loadCatalog("items", "2014");
        // The cloak the rules already know isn't listed twice, nor an entry
        // from a source that isn't one.
        QTRY_COMPARE(backend.catalogs().value("items-2014").toList().size(), 2);
        const QVariantList items = backend.catalogs().value("items-2014").toList();
        QCOMPARE(items[0].toMap().value("name").toString(), QString("Cloak of Displacement"));
        QCOMPARE(items[1].toMap().value("rarity").toString(), QString("Rare"));

        const int before = backend.derived().value("ac").toInt();
        backend.addCatalogItem(items[1].toMap());
        QTRY_VERIFY(table.calls().contains("entry bracers-of-the-table --rules 2014 --from wikidot --kind items"));
        QTRY_COMPARE(table.character("tove").value("equipment").toObject().value("magic").toArray().size(), 1);
        const QJsonObject item = table.character("tove").value("equipment").toObject().value("magic").toArray()[0].toObject();
        QVERIFY(item.value("attunement").toBool());
        QCOMPARE(item.value("effect").toObject().value("ac").toInt(), 3);  // nine is not a sane bonus
        QCOMPARE(item.value("url").toString(), QString("https://dnd2024.wikidot.com/magic-item:bracers-of-the-table"));
        QCOMPARE(backend.derived().value("ac").toInt(), before);  // not until attuned
        backend.changeEquipment("magic", 0, "attune");
        QCOMPARE(backend.derived().value("ac").toInt(), before + 3);
        QCOMPARE(backend.derived().value("abilities").toMap().value("str").toMap().value("score").toInt(), 19);
        QTRY_VERIFY(backend.loading().isEmpty());
    }
    void builderPicksFromTheCatalogs() {
        Table table;
        Backend backend(table.store(), table.helper());
        Builder builder(&backend);
        builder.start();
        builder.set("name", "Ysolde Marr");
        builder.set("className", "Fighter");
        backend.loadCatalog("species", "2024");
        QTRY_COMPARE(backend.catalogs().value("species-2024").toList().size(), 2);
        // A species from Open5e: what it brings arrives once it's read.
        const QVariantMap mushroom = backend.catalogs().value("species-2024").toList().at(1).toMap();
        builder.pickEntry("species", mushroom);
        QCOMPARE(builder.draft().value("species").toString(), QString("custom"));
        QCOMPARE(builder.draft().value("speciesName").toString(), QString("Mushroomfolk"));
        QTRY_COMPARE(builder.lookups().value("species").toString(), QString("found"));
        QVERIFY(table.calls().contains("entry toh_mushroomfolk --rules 2024 --from open5e --kind species"));
        QCOMPARE(builder.draft().value("speciesWiki").toMap().value("speed").toInt(), 25);
        // A 2024 background from the wiki: its own three abilities.
        backend.loadCatalog("background", "2024");
        QTRY_COMPARE(backend.catalogs().value("background-2024").toList().size(), 1);
        builder.pickEntry("background", backend.catalogs().value("background-2024").toList().at(0).toMap());
        QTRY_COMPARE(builder.lookups().value("background").toString(), QString("found"));
        QCOMPARE(builder.bonusRule().value("allowed").toStringList(), (QStringList{"str", "con", "wis"}));
        // A source that isn't one is refused.
        builder.pickEntry("species", QVariantMap{{"name", "X"}, {"from", "elsewhere"}, {"ref", "x"}});
        QCOMPARE(builder.draft().value("speciesName").toString(), QString("Mushroomfolk"));
        // Choosing one of the rules' own forgets the picked one.
        builder.set("species", "Human");
        QVERIFY(!builder.draft().contains("speciesRef"));
        builder.set("species", "custom");
        const QJsonObject made = builder.character();
        QCOMPARE(made.value("build").toObject().value("background").toString(), QString("Farmer"));
        QCOMPARE(made.value("build").toObject().value("feats").toArray(), QJsonArray{"Tough"});
        QCOMPARE(made.value("build").toObject().value("sources").toObject().value("background").toString(),
                 QString("https://dnd2024.wikidot.com/background:farmer"));
        QTRY_VERIFY(backend.loading().isEmpty());
    }

    void builderMakesACharacterWithAKit() {
        Table table;
        Backend backend(table.store(), table.helper());
        Builder builder(&backend);
        builder.start();
        builder.set("name", "Ysolde Marr");
        builder.set("className", "Fighter");
        builder.set("species", "Human");
        builder.set("background", "Soldier");
        builder.changeBonus("str", 1);
        builder.changeBonus("str", 1);
        builder.changeBonus("con", 1);
        builder.toggleSkill("perception");
        builder.toggleSkill("survival");
        builder.toggleSkill("acrobatics");  // the human's Skillful
        const QString id = builder.create();
        QCOMPARE(id, QString("ysolde-marr"));
        QVERIFY(!builder.active());
        QCOMPARE(backend.character().value("id").toString(), id);

        const QJsonObject c = table.character(id);
        QCOMPARE(c.value("rules").toString(), QString("2024"));
        QCOMPARE(c.value("sheetLevel").toInt(), 1);
        const QJsonObject build = c.value("build").toObject();
        QCOMPARE(build.value("abilities").toObject().value("str").toInt(), 17);
        QCOMPARE(build.value("skills").toArray().size(), 5);
        QCOMPARE(build.value("feats").toArray(), QJsonArray({"Savage Attacker"}));
        const QJsonObject e = c.value("equipment").toObject();
        QCOMPARE(e.value("armor").toObject().value("name").toString(), QString("Chain Mail"));
        // Greatsword, flail, eight javelins as one entry, and the soldier's
        // spear and shortbow.
        QCOMPARE(e.value("weapons").toArray().size(), 5);
        QCOMPARE(e.value("weapons").toArray()[2].toObject().value("qty").toInt(), 8);
        QCOMPARE(e.value("weapons").toArray()[4].toObject().value("name").toString(), QString("Shortbow"));
        QCOMPARE(e.value("coins").toObject().value("gp").toInt(), 4 + 14);
        bool healersKit = false;
        for (const QJsonValue &item : e.value("items").toArray())
            healersKit = healersKit || item.toObject().value("name").toString() == "Healer's Kit";
        QVERIFY(healersKit);
        QCOMPARE(c.value("hp").toObject().value("max").toInt(), 12);
        // The plugin can roll its attacks straight away.
        QCOMPARE(c.value("stats").toObject().value("weapons").toArray()[0].toObject().value("name").toString(),
                 QString("Greatsword"));
        QCOMPARE(c.value("stats").toObject().value("ac").toInt(), 16);

        // The same name again gets its own id.
        builder.start();
        builder.set("name", "Ysolde Marr");
        builder.set("className", "Wizard");
        builder.set("species", "custom");
        builder.set("speciesName", "Giff");
        builder.set("background", "Sage");
        builder.set("bgKit", "gold");
        QCOMPARE(builder.create(), QString("ysolde-marr-2"));
        // The sage's gold instead of its belongings.
        const QJsonObject wizard = table.character("ysolde-marr-2").value("equipment").toObject();
        QCOMPARE(wizard.value("coins").toObject().value("gp").toInt(), 5 + 50);
        QTRY_VERIFY(backend.loading().isEmpty());
    }

    void saysWhenTheHelperFails() {
        Table table;
        Backend backend(table.store(), {"/nonexistent/python3"});
        backend.startLevelUp();
        QTRY_COMPARE(backend.error(), QString("python"));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeFollowsRyokuWhenOmarchyIsAbsent() {
        QTemporaryDir omarchy, ryoku;
        const QString colors = ryoku.filePath("nomarchy-colors.toml");
        QVERIFY(write(colors, "accent = \"#fcaed1\"\nbackground = \"#100b0d\"\nforeground = \"#eddee2\"\n"));
        Theme theme(omarchy.path(), nullptr, {}, {}, colors);
        QCOMPARE(theme.accent(), QColor("#fcaed1"));
        QCOMPARE(theme.background(), QColor("#100b0d"));
        QVERIFY(!theme.light());

        // Omarchy's own theme wins when it has one.
        QVERIFY(QDir(omarchy.path()).mkpath("theme"));
        QVERIFY(write(omarchy.path() + "/theme/colors.toml", "accent = \"#112233\"\nbackground = \"#fafafa\"\n"));
        Theme both(omarchy.path(), nullptr, {}, {}, colors);
        QCOMPARE(both.accent(), QColor("#112233"));
        QVERIFY(both.light());
    }

    void themeNoticesARyokuPaletteThatAppearsOrGoes() {
        QTemporaryDir omarchy, home;
        const QString folder = home.filePath("cache/ryoku");
        const QString colors = folder + "/nomarchy-colors.toml";
        // Neither the file nor its folder exist yet.
        Theme theme(omarchy.path(), nullptr, {}, {}, colors);
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QSignalSpy changed(&theme, &Theme::changed);
        QVERIFY(QDir().mkpath(folder));
        QVERIFY(write(colors, "accent = \"#fcaed1\"\nbackground = \"#100b0d\"\n"));
        QTRY_COMPARE(theme.accent(), QColor("#fcaed1"));
        QVERIFY(changed.count() >= 1);
        QVERIFY(QFile::remove(colors));
        QTRY_COMPARE(theme.accent(), QColor("#FFD60A"));
    }

    void themeFollowsTheSystemWhenNoThemeIsThere() {
        QTemporaryDir omarchy;
        Theme theme(omarchy.path(), nullptr, {}, {}, {}, true);
        // One of the two system palettes, and its small corners, not the built-in yellow.
        const QColor background = theme.background();
        QVERIFY(background == QColor("#202020") || background == QColor("#f3f3f3"));
        QCOMPARE(theme.light(), background == QColor("#f3f3f3"));
        QCOMPARE(theme.radius(), 4);
        // A theme file takes over from the system.
        QVERIFY(QDir(omarchy.path()).mkpath("theme"));
        QVERIFY(write(omarchy.path() + "/theme/colors.toml", "accent = \"#112233\"\nbackground = \"#0e0e10\"\n"));
        QTRY_COMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.radius(), 0);
    }

    void systemPaletteFollowsItsModeAndAccent() {
        const auto dark = Theme::systemPalette(false, QColor("#0063b1"));
        QVERIFY(!dark.light);
        QCOMPARE(dark.colors.value("background"), QColor("#202020"));
        // A deep accent is lifted to read on a dark surface.
        QVERIFY(dark.colors.value("accent").lightness() > QColor("#0063b1").lightness());
        const auto light = Theme::systemPalette(true, QColor("#0063b1"));
        QVERIFY(light.light);
        QCOMPARE(light.colors.value("accent"), QColor("#0063b1"));
        QCOMPARE(light.colors.value("foreground"), QColor("#1b1b1b"));
        // No accent at all: Windows' default blue.
        QCOMPARE(Theme::systemPalette(true, QColor()).colors.value("accent"), QColor("#005fb8"));
        for (const char *key : {"red", "green", "selection", "muted", "blue"})
            QVERIFY2(dark.colors.contains(key) && light.colors.contains(key), qPrintable(key));
    }
    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheSystemLanguageWithoutOmarchy() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));

        // The regional catalog, then the base one under it.
        Translator regional(dir.path() + "/language", dir.path(), nullptr, {"pt-BR", "en-US"});
        QCOMPARE(regional.language(), QString("pt-BR"));
        QCOMPARE(regional.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(regional.translate("Main", "Open"), QString("Abrir"));
        Translator base(dir.path() + "/language", dir.path(), nullptr, {"da-DK"});
        QCOMPARE(base.translate("Main", "Save"), QString("Gem"));
        // A language with no catalog is English.
        Translator none(dir.path() + "/language", dir.path(), nullptr, {"fi-FI"});
        QCOMPARE(none.language(), QString("en"));

        // Omarchy's own choice wins over the system's.
        QVERIFY(write(dir.path() + "/language", "da\n"));
        Translator omarchy(dir.path() + "/language", dir.path(), nullptr, {"pt-BR"});
        QCOMPARE(omarchy.translate("Main", "Save"), QString("Gem"));
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }


    void windowLevelsUpFromTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Table table;
        Backend backend(table.store(), table.helper());
        Builder builder(&backend);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("builder", &builder);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        QCOMPARE(item(window->contentItem(), "characterName")->property("text").toString(), QString("Hollis"));
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(backend.character().value("name").toString(), QString("Mira"));
        QTest::keyClick(window, Qt::Key_Up);

        // Space starts the level-up and keeps the class; A takes the average.
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(backend.stepName(), QString("class"));
        QTRY_VERIFY(backend.canGoOn());
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(backend.stepName(), QString("hp"));
        QTest::keyClick(window, Qt::Key_A);
        QCOMPARE(backend.choices().value("hp").toMap().value("gain").toInt(), 10);
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(backend.stepName(), QString("asi"));

        // Down to Dexterity, and Right twice for +2.
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Right);
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(backend.choices().value("asi").toMap(), QVariantMap({{"dex", 2}}));
        QTRY_COMPARE(item(window->contentItem(), "pointsLeft")->property("text").toString(), QString("0 points left"));
        // F for a feat, where Enter picks the highlighted one; F again, and
        // the points are to spend afresh.
        QTRY_COMPARE(backend.feats().size(), 2);
        QTest::keyClick(window, Qt::Key_F);
        QTRY_COMPARE(item(window->contentItem(), "featList")->property("count").toInt(), 1);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(backend.choices().value("feat").toMap().value("name").toString(), QString("Tough"));
        QTest::keyClick(window, Qt::Key_F);
        QCOMPARE(backend.pointsLeft(), 2);
        QTest::keyClick(window, Qt::Key_Right);
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(backend.choices().value("asi").toMap(), QVariantMap({{"dex", 2}}));
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(backend.stepName(), QString("subclass"));

        // / searches; letters go to the field, not to the shortcuts; Enter
        // picks the match.
        QTRY_COMPARE(backend.subclasses().size(), 2);
        QTest::keyClick(window, Qt::Key_Slash);
        for (const char letter : {'g', 'u', 'n'})
            QTest::keyClick(window, letter);
        QTRY_COMPARE(item(window->contentItem(), "subclassList")->property("count").toInt(), 1);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(backend.choices().value("subclass").toMap().value("name").toString(), QString("Gunslinger"));
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(backend.leveling());
        QTRY_VERIFY(backend.canGoOn());
        QTest::keyClick(window, Qt::Key_Space);

        // Enter masters the highlighted weapon, and again lets it go.
        QTRY_COMPARE(backend.stepName(), QString("mastery"));
        QVERIFY(item(window->contentItem(), "masteryList"));
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(backend.choices().value("masteries").toStringList().size(), 1);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(backend.choices().value("masteries").toStringList().size(), 0);
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(backend.choices().value("masteries").toStringList().size(), 1);
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(backend.stepName(), QString("review"));
        QVERIFY(item(window->contentItem(), "reviewRows"));

        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(backend.result().value("ok").toBool());
        QTRY_COMPARE(item(window->contentItem(), "resultTitle")->property("text").toString(), QString("Hollis is now level 4"));

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void aSecondStartHandsItsCharacterOver() {
        QTemporaryDir dir;
        SingleInstance first(dir.filePath("characters.json"));
        SingleInstance other(dir.filePath("other/characters.json"));
        QVERIFY(first.name() != other.name());
        // Nothing open yet: the start opens its own window.
        QVERIFY(!SingleInstance(dir.filePath("characters.json")).handOff("hollis"));
        QVERIFY(first.listen());
        QSignalSpy got(&first, &SingleInstance::messageReceived);
        // handOff waits for the window's side, so it runs beside the loop.
        bool handed = false;
        QTimer::singleShot(0, [&] { handed = SingleInstance(dir.filePath("characters.json")).handOff("hollis"); });
        QTRY_COMPARE(got.count(), 1);
        QVERIFY(handed);
        QCOMPARE(got.at(0).at(0).toString(), QString("hollis"));
        // Another list's app is never handed to.
        QVERIFY(!other.handOff("mira"));
    }

    void windowShowsTheSheetsFeatures() {
        Window w;
        QVERIFY(w.window && QTest::qWaitForWindowExposed(w.window));
        w.window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        // Hollis's sheet, somewhere that exists.
        const QString pdf = w.table.dir.filePath("hollis.pdf");
        QVERIFY(write(pdf, "%PDF"));
        QByteArray store = kStore;
        store.replace("/sheets/hollis.pdf", pdf.toUtf8());
        QVERIFY(write(w.table.store() + ".new", store));
        QVERIFY(QFile::remove(w.table.store()));
        QVERIFY(QFile::rename(w.table.store() + ".new", w.table.store()));
        QTRY_COMPARE(w.backend.character().value("pdf").toString(), pdf);
        w.backend.selectId("hollis");

        QTest::keyClick(w.window, Qt::Key_F);
        auto *page = w.window->findChild<QObject *>("featuresView");
        QVERIFY(page);
        QTRY_COMPARE(page->property("rows").toList().size(), 5);   // two titles, three features
        QVERIFY(w.table.calls().contains("traits " + pdf));
        // Opening it again reads nothing new: the sheet hasn't changed.
        QTest::keyClick(w.window, Qt::Key_Escape);
        QTest::keyClick(w.window, Qt::Key_F);
        QTest::qWait(200);
        QCOMPARE(w.table.calls().count("traits "), 1);

        // The highlight starts on a feature, and ↓ skips the section title.
        QCOMPARE(page->property("selected").toInt(), 1);
        QTest::keyClick(w.window, Qt::Key_Down);
        QCOMPARE(page->property("selected").toInt(), 3);

        // / searches the descriptions and the choices within a feature too.
        QTest::keyClick(w.window, Qt::Key_Slash);
        w.type("grit");
        QTRY_COMPARE(page->property("rows").toList().size(), 2);
        QCOMPARE(page->property("rows").toList().at(1).toMap().value("feature").toMap().value("name").toString(),
                 QString("Trick Shots"));
        QTest::keyClick(w.window, Qt::Key_Escape);   // leaves the search, and clears it
        QTRY_COMPARE(page->property("rows").toList().size(), 5);
        QTest::keyClick(w.window, Qt::Key_Escape);   // back to the character
        QTRY_COMPARE(w.window->property("view").toString(), QString("overview"));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    void deathSavesFollowTheRules() {
        Table table;
        Backend backend(table.store(), table.helper());   // Hollis: 30 of 36
        const auto saves = [&] {
            return table.character("hollis").value("extras").toObject().value("table").toObject().value("deathSaves").toObject();
        };
        QVERIFY(backend.rollDeathSave(15).isEmpty());   // not down
        QVERIFY(backend.changeHp("30"));
        QVERIFY(saves().isEmpty());                      // going down isn't a failure
        QCOMPARE(backend.rollDeathSave(15).value("outcome").toString(), QString("success"));
        QCOMPARE(backend.rollDeathSave(9).value("outcome").toString(), QString("failure"));
        QCOMPARE(saves(), (QJsonObject{{"success", 1}, {"fail", 1}}));
        // Damage while down is a failure; a 1 is two, and three is death.
        QVERIFY(backend.changeHp("4"));
        QCOMPARE(saves().value("fail").toInt(), 2);
        const QVariantMap last = backend.rollDeathSave(1);
        QCOMPARE(last.value("outcome").toString(), QString("two"));
        QVERIFY(last.value("dead").toBool());
        QCOMPARE(saves().value("fail").toInt(), 3);
        QVERIFY(backend.rollDeathSave(20).isEmpty());    // no more saves
        // By hand: one taken back.
        backend.markDeathSave(false, -1);
        QCOMPARE(saves().value("fail").toInt(), 2);
        // Healing ends them.
        QVERIFY(backend.changeHp("+5"));
        QVERIFY(saves().isEmpty());
        // A 20 brings them back with 1 hit point.
        QVERIFY(backend.changeHp("=0"));
        backend.rollDeathSave(12);
        const QVariantMap up = backend.rollDeathSave(20);
        QCOMPARE(up.value("outcome").toString(), QString("revived"));
        QCOMPARE(table.character("hollis").value("hp").toObject().value("current").toInt(), 1);
        QVERIFY(saves().isEmpty());
        // Rolled here when no roll is given: a d20.
        QVERIFY(backend.changeHp("=0"));
        const int d20 = backend.rollDeathSave().value("roll").toInt();
        QVERIFY(d20 >= 1 && d20 <= 20);
        QCOMPARE(table.character("hollis").value("custom").toString(), QString("keep"));
    }

    void conditionsAndExhaustion() {
        Table table;
        Backend backend(table.store(), table.helper());
        const auto t = [&] { return table.character("hollis").value("extras").toObject().value("table").toObject(); };
        backend.toggleCondition("poisoned");
        backend.toggleCondition("Prone");
        backend.toggleCondition("Sleepy");                // not a condition
        QCOMPARE(t().value("conditions").toArray(), (QJsonArray{"Poisoned", "Prone"}));
        backend.toggleCondition("POISONED");
        QCOMPARE(t().value("conditions").toArray(), QJsonArray{"Prone"});
        backend.setExhaustion(9);
        QCOMPARE(t().value("exhaustion").toInt(), 6);
        // A long rest takes one level away, and ends any death saves.
        QVERIFY(backend.changeHp("=0"));
        backend.rollDeathSave(3);
        backend.longRest();
        QCOMPARE(t().value("exhaustion").toInt(), 5);
        QVERIFY(!t().contains("deathSaves"));
        QVERIFY(backend.notice().value("back").toStringList().contains("@exhaustion"));
        QCOMPARE(t().value("conditions").toArray(), QJsonArray{"Prone"});
        backend.setExhaustion(0);
        QVERIFY(!t().contains("exhaustion"));
    }

    void windowDeathSavesAndConditions() {
        Window w;
        QVERIFY(w.window && QTest::qWaitForWindowExposed(w.window));
        w.window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        auto *saves = w.window->findChild<QQuickItem *>("deathSaves");
        QVERIFY(!saves->isVisible());
        QVERIFY(w.backend.changeHp("30"));
        QTRY_VERIFY(saves->isVisible());
        const auto table = [&] { return w.table.character("hollis").value("extras").toObject().value("table").toObject(); };
        QTest::keyClick(w.window, Qt::Key_D);
        QTRY_VERIFY(!table().value("deathSaves").toObject().isEmpty() || w.backend.character().value("hp").toMap().value("current").toInt() == 1);

        // K: the conditions; ↓ and Enter switch the second on, Space off and on.
        QTest::keyClick(w.window, Qt::Key_K);
        auto *dialog = w.window->findChild<QObject *>("conditionDialog");
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::keyClick(w.window, Qt::Key_Down);
        QTest::keyClick(w.window, Qt::Key_Return);
        QTRY_COMPARE(table().value("conditions").toArray(), QJsonArray{"Charmed"});
        // To exhaustion at the end, and up a level.
        for (int i = 0; i < 20; ++i)
            QTest::keyClick(w.window, Qt::Key_Down);
        QTest::keyClick(w.window, Qt::Key_Right);
        QTest::keyClick(w.window, Qt::Key_Right);
        QTest::keyClick(w.window, Qt::Key_Left);
        QTRY_COMPARE(table().value("exhaustion").toInt(), 1);
        QTest::keyClick(w.window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        auto *card = w.window->findChild<QQuickItem *>("conditionsCard");
        QVERIFY(card->isVisible());
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    void spellSlotsFollowClassAndLevel() {
        const auto slotsOf = [](const char *cls, int level, const char *rules = "2014", const char *sub = "") {
            QJsonObject c{{"className", cls}, {"milestone", true}, {"level", level}, {"rules", rules}};
            if (*sub)
                c["subclass"] = QJsonObject{{"name", sub}};
            QList<int> out;
            for (const QJsonValue &v : Character::spellSlots(c).value("slots").toArray())
                out << v.toObject().value("max").toInt();
            return out;
        };
        QCOMPARE(slotsOf("Wizard", 5), (QList<int>{4, 3, 2}));
        QCOMPARE(slotsOf("Cleric", 20), (QList<int>{4, 3, 3, 3, 3, 2, 2, 1, 1}));
        // A paladin casts from 2nd level in the 2014 rules, from 1st in 2024.
        QCOMPARE(slotsOf("Paladin", 1), QList<int>{});
        QCOMPARE(slotsOf("Paladin", 1, "2024"), QList<int>{2});
        QCOMPARE(slotsOf("Paladin", 5), (QList<int>{4, 2}));
        QCOMPARE(slotsOf("Artificer", 3), QList<int>{3});
        // Eldritch Knights from 3rd level, a third of a caster.
        QCOMPARE(slotsOf("Fighter", 3, "2014", "Eldritch Knight"), QList<int>{2});
        QCOMPARE(slotsOf("Fighter", 7, "2014", "Eldritch Knight"), (QList<int>{4, 2}));
        QCOMPARE(slotsOf("Fighter", 7), QList<int>{});
        // A warlock's are pact slots, all of one level.
        const QJsonObject warlock = Character::spellSlots(
            QJsonObject{{"className", "Warlock"}, {"milestone", true}, {"level", 11}});
        QVERIFY(warlock.value("slots").toArray().isEmpty());
        QCOMPARE(warlock.value("pact").toObject().value("max").toInt(), 3);
        QCOMPARE(warlock.value("pact").toObject().value("level").toInt(), 5);
        QVERIFY(Character::spellSlots(QJsonObject{{"className", "Wizard"}}).value("prepares").toBool());
        QVERIFY(!Character::spellSlots(QJsonObject{{"className", "Sorcerer"}}).value("prepares").toBool());
    }

    void castingSpendsSlotsAndRestsBringThemBack() {
        Table table;
        // Tove casts as a warlock here: level 3, two pact slots of 2nd level.
        QVERIFY(write(table.store(), QByteArray(kStore).replace("\"Rogue\"", "\"Warlock\"")
                                         .replace("\"Wizard\", \"xp\": 1000, \"milestone\": false, \"sheetLevel\": 2",
                                                  "\"Wizard\", \"xp\": 1000, \"milestone\": false, \"sheetLevel\": 3")));
        Backend backend(table.store(), table.helper());
        backend.selectId("mira");   // a wizard of 3rd level: 4 and 2
        const auto used = [&](const char *id) {
            return table.character(id).value("extras").toObject().value("table").toObject();
        };
        QCOMPARE(backend.castSpell(1, 1), QString());
        QCOMPARE(used("mira").value("slotsUsed").toObject(), (QJsonObject{{"1", 1}}));
        // Not with a slot below the spell's level, nor one there isn't.
        QCOMPARE(backend.castSpell(2, 1), QString("no-slot"));
        QCOMPARE(backend.castSpell(3, 3), QString("no-slot"));
        QCOMPARE(backend.castSpell(1, 2), QString());
        QCOMPARE(backend.castSpell(2, 2), QString());
        QCOMPARE(backend.castSpell(2, 2), QString("no-slot"));
        // A cantrip or a ritual takes none.
        QCOMPARE(backend.castSpell(0, 0), QString());
        QCOMPARE(backend.derived().value("spellSlots").toMap().value("slots").toList().at(1).toMap().value("left").toInt(), 0);
        // By hand: one back, one more used; never past the ends.
        backend.useSlot(2, -1);
        backend.useSlot(1, 9);
        QCOMPARE(used("mira").value("slotsUsed").toObject(), (QJsonObject{{"1", 4}, {"2", 1}}));
        backend.shortRest(0);
        QCOMPARE(used("mira").value("slotsUsed").toObject().value("1").toInt(), 4);
        backend.longRest();
        QVERIFY(!used("mira").contains("slotsUsed"));
        QVERIFY(backend.notice().value("back").toStringList().contains("@slots"));

        backend.selectId("tove");
        QCOMPARE(backend.castSpell(1, -1), QString());
        QCOMPARE(backend.castSpell(3, -1), QString("no-slot"));
        QCOMPARE(used("tove").value("pactUsed").toInt(), 1);
        backend.shortRest(0);
        QVERIFY(!used("tove").contains("pactUsed"));
    }

    void spellbookKeepsPreparedAndOwnSpells() {
        Table table;
        Backend backend(table.store(), table.helper());
        backend.selectId("mira");
        const auto book = [&] {
            return table.character("mira").value("extras").toObject().value("spellbook").toObject();
        };
        QCOMPARE(backend.addSpell({{"name", " Shield "}, {"level", 1}, {"school", "Abjuration"}, {"junk", "x"}}), QString());
        QCOMPARE(backend.addSpell({{"name", "shield"}, {"level", 1}}), QString("exists"));
        QCOMPARE(backend.addSpell({{"name", "  "}}), QString("name"));
        QCOMPARE(backend.addSpell({{"name", "Wish"}, {"level", 40}}), QString());
        const QJsonArray own = book().value("own").toArray();
        QCOMPARE(own.size(), 2);
        QCOMPARE(own.at(0).toObject(), (QJsonObject{{"name", "Shield"}, {"level", 1}, {"school", "Abjuration"}}));
        QCOMPARE(own.at(1).toObject().value("level").toInt(), 9);

        backend.setPrepared({"Shield", "Wish", "shield", ""});
        QCOMPARE(book().value("prepared").toArray(), (QJsonArray{"Shield", "Wish"}));
        // Removed from the book, it isn't prepared either.
        backend.removeSpell(0);
        QCOMPARE(book().value("own").toArray().size(), 1);
        QCOMPARE(book().value("prepared").toArray(), QJsonArray{"Wish"});
        backend.removeSpell(7);
        QCOMPARE(book().value("own").toArray().size(), 1);

        // What a spell does, once; a missing page is remembered as missing.
        backend.loadSpell("Shield");
        QTRY_COMPARE(backend.spellTexts().value("shield").toMap().value("time").toString(), QString("1 reaction"));
        backend.loadSpell("Nowhere");
        QTRY_VERIFY(backend.spellTexts().value("nowhere").toMap().value("missing").toBool());
        backend.loadSpell("Shield");
        QCOMPARE(table.calls().count("spell Shield"), 1);
    }

    void windowCastsAndPreparesSpells() {
        Window w;
        QVERIFY(w.window && QTest::qWaitForWindowExposed(w.window));
        w.window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        // Mira, a wizard of 3rd level without a sheet, has a spell of her own.
        QVERIFY(write(w.table.store() + ".new", QByteArray(kStore).replace("\"sheetLevel\": 2", "\"sheetLevel\": 3")));
        QVERIFY(QFile::remove(w.table.store()));
        QVERIFY(QFile::rename(w.table.store() + ".new", w.table.store()));
        w.backend.selectId("mira");
        QTRY_COMPARE(w.backend.derived().value("spellSlots").toMap().value("slots").toList().size(), 2);
        QCOMPARE(w.backend.addSpell({{"name", "Shield"}, {"level", 1}}), QString());
        QTest::keyClick(w.window, Qt::Key_M);
        auto *page = w.window->findChild<QObject *>("spellsView");
        QTRY_VERIFY(page->property("visible").toBool());
        QTRY_COMPARE(page->property("rows").toList().size(), 2);   // "Level 1", Shield
        QCOMPARE(page->property("row").toMap().value("spell").toMap().value("name").toString(), QString("Shield"));
        // What it does comes from the wiki.
        QTRY_COMPARE(w.backend.spellTexts().value("shield").toMap().value("text").toString(),
                     QString("An invisible barrier of magic appears."));

        // A level 1 or a level 2 slot: the dialog asks, and 2 picks the second.
        QTest::keyClick(w.window, Qt::Key_Return);
        auto *dialog = w.window->findChild<QObject *>("castDialog");
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::keyClick(w.window, Qt::Key_2);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(w.table.character("mira").value("extras").toObject().value("table").toObject().value("slotsUsed").toObject(),
                 (QJsonObject{{"2", 1}}));
        // The last level 2 slot, then only level 1 is left: cast at once.
        w.backend.useSlot(2, 1);
        QTest::keyClick(w.window, Qt::Key_Return);
        QTRY_COMPARE(w.table.character("mira").value("extras").toObject().value("table").toObject().value("slotsUsed").toObject(),
                     (QJsonObject{{"1", 1}, {"2", 2}}));
        QVERIFY(!dialog->property("opened").toBool());

        // P prepares it, and V then lists only what's prepared.
        QTest::keyClick(w.window, Qt::Key_P);
        QTRY_COMPARE(w.table.character("mira").value("extras").toObject().value("spellbook").toObject().value("prepared").toArray(),
                     QJsonArray{"Shield"});
        QTRY_COMPARE(page->property("preparedCount").toInt(), 1);
        QTest::keyClick(w.window, Qt::Key_P);
        QTRY_COMPARE(page->property("preparedCount").toInt(), 0);
        QTest::keyClick(w.window, Qt::Key_V);
        QTRY_COMPARE(page->property("rows").toList().size(), 0);
        QTest::keyClick(w.window, Qt::Key_V);

        // A adds one from the class's list: the search finds Fireball.
        QTest::keyClick(w.window, Qt::Key_A);
        auto *add = w.window->findChild<QObject *>("addSpellDialog");
        QTRY_VERIFY(add->property("opened").toBool());
        w.type("fire");
        QTest::keyClick(w.window, Qt::Key_Return);
        QTRY_VERIFY(!add->property("visible").toBool());
        QTRY_COMPARE(page->property("rows").toList().size(), 4);   // Level 1, Shield, Level 3, Fireball
        const QJsonArray own = w.table.character("mira").value("extras").toObject().value("spellbook").toObject().value("own").toArray();
        QCOMPARE(own.at(1).toObject().value("level").toInt(), 3);

        // Delete takes the highlighted one of the character's own away.
        page->setProperty("selected", 3);
        QTest::keyClick(w.window, Qt::Key_Delete);
        QTRY_COMPARE(page->property("rows").toList().size(), 2);
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    void windowReadsTheSheetsSpells() {
        Window w;
        QVERIFY(w.window && QTest::qWaitForWindowExposed(w.window));
        const QString pdf = w.table.dir.filePath("hollis.pdf");
        QVERIFY(write(pdf, "%PDF"));
        // Hollis as a cleric, with a sheet.
        QByteArray store = QByteArray(kStore).replace("/sheets/hollis.pdf", pdf.toUtf8()).replace("\"Fighter\"", "\"Cleric\"");
        QVERIFY(write(w.table.store() + ".new", store));
        QVERIFY(QFile::remove(w.table.store()));
        QVERIFY(QFile::rename(w.table.store() + ".new", w.table.store()));
        QTRY_COMPARE(w.backend.character().value("className").toString(), QString("Cleric"));
        w.window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        QTest::keyClick(w.window, Qt::Key_M);
        auto *page = w.window->findChild<QObject *>("spellsView");
        // Cantrips, Fire Bolt, Level 1, Bless, Detect Magic, Level 2, Aid.
        QTRY_COMPARE(page->property("rows").toList().size(), 7);
        // The sheet's P marks Bless; Aid is always prepared and not counted.
        QCOMPARE(page->property("preparedCount").toInt(), 1);
        QCOMPARE(page->property("castings").toList().value(0).toMap().value("dc").toString(), QString("13"));
        // Only prepared: Bless and Aid, and the cantrip.
        QTest::keyClick(w.window, Qt::Key_V);
        QTRY_COMPARE(page->property("rows").toList().size(), 6);
        QTest::keyClick(w.window, Qt::Key_V);
        // Detect Magic is a ritual: a slot of 1 or 2, or none.
        page->setProperty("selected", 4);
        QTest::keyClick(w.window, Qt::Key_Return);
        auto *dialog = w.window->findChild<QObject *>("castDialog");
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(dialog->property("ways").toList().size(), 3);
        QTest::keyClick(w.window, Qt::Key_3);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(!w.table.character("hollis").value("extras").toObject().value("table").toObject().contains("slotsUsed"));
        // Preparing Detect Magic keeps the sheet's Bless.
        QTest::keyClick(w.window, Qt::Key_P);
        QTRY_COMPARE(w.table.character("hollis").value("extras").toObject().value("spellbook").toObject().value("prepared").toArray(),
                     (QJsonArray{"Bless", "Detect Magic [R]"}));
        QVERIFY(!w.table.calls().contains("apply") && !w.table.calls().contains("fill"));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    void windowAddsHidesAndRemovesFeatures() {
        Window w;
        QVERIFY(w.window && QTest::qWaitForWindowExposed(w.window));
        w.window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        const QString pdf = w.table.dir.filePath("hollis.pdf");
        QVERIFY(write(pdf, "%PDF"));
        QByteArray store = kStore;
        store.replace("/sheets/hollis.pdf", pdf.toUtf8());
        QVERIFY(write(w.table.store() + ".new", store));
        QVERIFY(QFile::remove(w.table.store()));
        QVERIFY(QFile::rename(w.table.store() + ".new", w.table.store()));
        QTRY_COMPARE(w.backend.character().value("pdf").toString(), pdf);
        w.backend.selectId("hollis");
        QTest::keyClick(w.window, Qt::Key_F);
        auto *page = w.window->findChild<QObject *>("featuresView");
        QTRY_COMPARE(page->property("rows").toList().size(), 5);

        // Delete hides Second Wind; the sheet isn't asked to change.
        QCOMPARE(page->property("row").toMap().value("feature").toMap().value("name").toString(), QString("Second Wind"));
        QTest::keyClick(w.window, Qt::Key_Delete);
        QTRY_COMPARE(page->property("rows").toList().size(), 3);   // Fighter Features goes with it
        QCOMPARE(page->property("hiddenCount").toInt(), 1);
        QCOMPARE(w.table.character("hollis").value("extras").toObject().value("hiddenFeatures").toArray(),
                 QJsonArray{"Second Wind"});
        QVERIFY(!w.table.calls().contains("apply") && !w.table.calls().contains("fill"));
        // V shows it, dimmed; Delete on it brings it back for good.
        QTest::keyClick(w.window, Qt::Key_V);
        QTRY_COMPARE(page->property("rows").toList().size(), 5);
        page->setProperty("selected", 1);
        QVERIFY(page->property("row").toMap().value("hidden").toBool());
        QTest::keyClick(w.window, Qt::Key_Delete);
        QTRY_COMPARE(page->property("hiddenCount").toInt(), 0);
        QTest::keyClick(w.window, Qt::Key_V);

        // A adds one of the character's own, with what it does.
        QTest::keyClick(w.window, Qt::Key_A);
        auto *dialog = w.window->findChild<QObject *>("featureDialog");
        QTRY_VERIFY(dialog->property("opened").toBool());
        w.type("Lucky Coin");
        QTest::keyClick(w.window, Qt::Key_Return);
        w.type("1 / Long Rest");
        QTest::keyClick(w.window, Qt::Key_Return);
        w.type("Reroll a die.");
        QTest::keyClick(w.window, Qt::Key_Return, Qt::ControlModifier);
        QTRY_VERIFY(!dialog->property("visible").toBool());   // closed, animation and all
        QTRY_COMPARE(page->property("rows").toList().size(), 7);
        const QJsonObject coin = w.table.character("hollis").value("extras").toObject().value("traits").toArray().at(0).toObject();
        QCOMPARE(coin.value("name").toString(), QString("Lucky Coin"));
        QCOMPARE(coin.value("uses").toString(), QString("1 / Long Rest"));
        QCOMPARE(coin.value("text").toString(), QString("Reroll a die."));

        // The same name again is refused, and the dialog says why.
        QTest::keyClick(w.window, Qt::Key_A);
        QTRY_VERIFY(dialog->property("opened").toBool());
        w.type("lucky coin");
        QTest::keyClick(w.window, Qt::Key_Return);
        QTest::keyClick(w.window, Qt::Key_Return);
        QTest::keyClick(w.window, Qt::Key_Return, Qt::ControlModifier);
        QTRY_COMPARE(dialog->property("problem").toString(), QString("exists"));
        QTest::keyClick(w.window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());   // closed, animation and all

        // Enter on it changes it.
        page->setProperty("selected", 6);
        QCOMPARE(page->property("row").toMap().value("own").toBool(), true);
        QTest::keyClick(w.window, Qt::Key_Return);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::keyClick(w.window, Qt::Key_End);
        w.type("!");
        QTest::keyClick(w.window, Qt::Key_Return);
        QTest::keyClick(w.window, Qt::Key_Return);
        QTest::keyClick(w.window, Qt::Key_Return, Qt::ControlModifier);
        QTRY_COMPARE(w.table.character("hollis").value("extras").toObject().value("traits").toArray().at(0)
                         .toObject().value("name").toString(), QString("Lucky Coin!"));
        QCOMPARE(w.table.character("hollis").value("extras").toObject().value("traits").toArray().size(), 1);

        QTRY_VERIFY(!dialog->property("visible").toBool());

        // B's page shows it among the traits, by name.
        QTest::keyClick(w.window, Qt::Key_B);
        auto *equipment = w.window->findChild<QObject *>("equipmentView");
        const auto listed = [&] {
            for (const QVariant &r : equipment->property("rows").toList())
                if (r.toMap().value("name").toString() == "Lucky Coin!")
                    return true;
            return false;
        };
        QTRY_VERIFY(listed());

        // Delete on the Features page removes it.
        QTest::keyClick(w.window, Qt::Key_F);
        QTRY_COMPARE(page->property("rows").toList().size(), 7);
        page->setProperty("selected", 6);
        QTest::keyClick(w.window, Qt::Key_Delete);
        QTRY_COMPARE(page->property("rows").toList().size(), 5);
        QVERIFY(w.table.character("hollis").value("extras").toObject().value("traits").toArray().isEmpty());
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    void windowFitsANarrowWindow() {
        Window w;
        QVERIFY(w.window && QTest::qWaitForWindowExposed(w.window));
        w.window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        w.backend.selectId("hollis");
        auto *list = item(w.window->contentItem(), "listPane");
        QVERIFY(list->isVisible());

        // C hides the list, and it stays hidden the next time.
        QTest::keyClick(w.window, Qt::Key_C);
        QTRY_VERIFY(!list->isVisible());
        QVERIFY(!Backend(w.table.store(), w.table.helper()).listOpen());
        // ↑ ↓ still switch characters.
        QTest::keyClick(w.window, Qt::Key_Down);
        QCOMPARE(w.backend.character().value("id").toString(), QString("mira"));
        QTest::keyClick(w.window, Qt::Key_Up);

        // In a narrow window the Equipment page puts its summary on top.
        w.window->resize(700, 800);
        QTest::keyClick(w.window, Qt::Key_E);
        auto *equipment = w.window->findChild<QObject *>("equipmentView");
        QVERIFY(equipment);
        QTRY_VERIFY(equipment->property("stacked").toBool());
        auto *summary = item(w.window->contentItem(), "equipmentSummary");
        auto *rows = item(w.window->contentItem(), "equipmentList");
        QVERIFY(summary->mapToScene({0, 0}).y() < rows->mapToScene({0, 0}).y());
        // Nothing reaches past the window's edge.
        QVERIFY(summary->mapToScene({summary->width(), 0}).x() <= w.window->width());

        QTest::keyClick(w.window, Qt::Key_C);
        QTRY_VERIFY(list->isVisible());
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    void windowRestsAndSpendsFromTheKeyboard() {
        Window w;
        QVERIFY(w.window && QTest::qWaitForWindowExposed(w.window));
        w.window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        w.backend.selectId("hollis");  // a 2024 fighter: Second Wind, Action Surge
        auto left = [&](int i) { return w.backend.derived().value("resources").toList()[i].toMap().value("left").toInt(); };

        // 1 and 2 use them.
        QTest::keyClick(w.window, Qt::Key_1);
        QTest::keyClick(w.window, Qt::Key_2);
        QCOMPARE(left(0), 1);
        QCOMPARE(left(1), 0);

        // R, one die (the default), what was rolled, Enter.
        auto *dialog = w.window->findChild<QObject *>("shortRestDialog");
        QTest::keyClick(w.window, Qt::Key_R);
        QTRY_VERIFY(dialog->property("opened").toBool());
        // The window's keys wait while it's open; ↑ ↓ set the dice, and
        // what's typed is the roll.
        QVERIFY(w.window->property("asking").toBool());
        QTest::keyClick(w.window, Qt::Key_Up);
        QTest::keyClick(w.window, Qt::Key_Down);
        QCOMPARE(dialog->property("dice").toInt(), 1);
        w.type("5");
        QTest::keyClick(w.window, Qt::Key_Return);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(w.table.character("hollis").value("hp").toObject().value("current").toInt(), 35);
        QCOMPARE(w.backend.derived().value("hitDiceLeft").toInt(), 2);
        QCOMPARE(left(0), 2);
        QCOMPARE(left(1), 1);

        // Grit, added by name: the rules fill in the rest.
        auto *add = qobject_cast<QQuickItem *>(item(w.window->contentItem(), "addResourceButton"));
        QVERIFY(add);
        QMetaObject::invokeMethod(add, "clicked");
        auto *resource = w.window->findChild<QObject *>("resourceDialog");
        QTRY_VERIFY(resource->property("opened").toBool());
        w.type("grit");
        QTRY_VERIFY(resource->property("isKnown").toBool());
        QTest::keyClick(w.window, Qt::Key_Return);
        QTRY_VERIFY(!resource->property("visible").toBool());
        QCOMPARE(w.backend.derived().value("resources").toList().size(), 3);
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    void windowFindsGunsByWhatTheyAre() {
        Window w;
        QVERIFY(w.window && QTest::qWaitForWindowExposed(w.window));
        w.window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        w.backend.selectId("tove");
        QTest::keyClick(w.window, Qt::Key_E);
        auto *picker = w.window->findChild<QObject *>("addPicker");
        QTest::keyClick(w.window, Qt::Key_A);
        QTRY_VERIFY(picker->property("opened").toBool());
        auto names = [&] {
            QStringList out;
            for (const QVariant &e : picker->property("entries").toList())
                if (!e.toMap().value("typed").toBool())
                    out << e.toMap().value("name").toString();
            return out;
        };
        // None of their names says gun; their descriptions do.
        w.type("gunslinger");
        QTRY_VERIFY(names().contains("Palm Pistol"));
        QCOMPARE(names().size(), 7);
        for (int i = 0; i < 10; ++i)
            QTest::keyClick(w.window, Qt::Key_Backspace);
        w.type("firearm");
        // The Gunslinger's seven, the Guide's eight more, Pistol and Musket,
        // and their bullets.
        QTRY_COMPARE(names().size(), 18);
        QVERIFY(names().contains("Firearm Bullets (10)"));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    void windowKeepsEquipmentFromTheKeyboard() {
        Window w;
        QVERIFY(w.window && QTest::qWaitForWindowExposed(w.window));
        w.window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        w.backend.selectId("tove");

        QTest::keyClick(w.window, Qt::Key_E);
        QCOMPARE(w.window->property("view").toString(), QString("equipment"));
        auto *picker = w.window->findChild<QObject *>("addPicker");
        QVERIFY(picker);
        QTest::keyClick(w.window, Qt::Key_A);
        QTRY_VERIFY(picker->property("opened").toBool());
        // Letters go to the search, not to the window's keys.
        w.type("rapier");
        QTest::keyClick(w.window, Qt::Key_Return);
        QTRY_VERIFY(!picker->property("visible").toBool());
        QCOMPARE(w.table.character("tove").value("equipment").toObject().value("weapons").toArray()[0].toObject().value("name").toString(),
                 QString("Rapier"));

        // ← → make it magic; P says it isn't trained with it after all.
        QTest::keyClick(w.window, Qt::Key_Right);
        QTest::keyClick(w.window, Qt::Key_Right);
        QCOMPARE(w.table.character("tove").value("equipment").toObject().value("weapons").toArray()[0].toObject().value("magic").toInt(), 2);
        QTest::keyClick(w.window, Qt::Key_P);
        QCOMPARE(w.backend.derived().value("attacks").toList()[0].toMap().value("proficient").toBool(), false);

        // A shield, and the Armor Class follows.
        QTest::keyClick(w.window, Qt::Key_A);
        QTRY_VERIFY(picker->property("opened").toBool());
        w.type("shield");
        QTest::keyClick(w.window, Qt::Key_Return);
        QTRY_VERIFY(!picker->property("visible").toBool());
        QCOMPARE(w.backend.derived().value("ac").toInt(), 12);

        // Gold: down past the weapon and the shield to the coins, then Shift+→.
        for (int i = 0; i < 3; ++i)
            QTest::keyClick(w.window, Qt::Key_Down);
        QTest::keyClick(w.window, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(w.table.character("tove").value("equipment").toObject().value("coins").toObject().value("gp").toInt(), 10);

        // Delete takes the rapier away again; Esc goes back.
        for (int i = 0; i < 3; ++i)
            QTest::keyClick(w.window, Qt::Key_Up);
        QTest::keyClick(w.window, Qt::Key_Delete);
        QVERIFY(w.table.character("tove").value("equipment").toObject().value("weapons").toArray().isEmpty());
        QTest::keyClick(w.window, Qt::Key_Escape);
        QCOMPARE(w.window->property("view").toString(), QString("overview"));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    void windowKeepsTheTableFromTheKeyboard() {
        Window w;
        FakePicker picker;
        w.backend.setFilePicker(&picker);
        QVERIFY(w.window && QTest::qWaitForWindowExposed(w.window));
        w.window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(w.window));
        w.backend.selectId("hollis");

        // H, then damage and Enter.
        QTest::keyClick(w.window, Qt::Key_H);
        w.type("7");
        QTest::keyClick(w.window, Qt::Key_Return);
        QCOMPARE(w.table.character("hollis").value("hp").toObject().value("current").toInt(), 23);
        // Text that isn't a change stays, and nothing is saved.
        QTest::keyClick(w.window, Qt::Key_H);
        w.type("ow");
        QTest::keyClick(w.window, Qt::Key_Return);
        QCOMPARE(item(w.window->contentItem(), "hpField")->property("text").toString(), QString("ow"));
        QTest::keyClick(w.window, Qt::Key_Escape);
        // L, a long rest, once out of the field.
        QTest::keyClick(w.window, Qt::Key_L);
        QCOMPARE(w.table.character("hollis").value("hp").toObject().value("current").toInt(), 36);

        // X: a milestone level.
        QTest::keyClick(w.window, Qt::Key_X);
        w.type("4");
        QTest::keyClick(w.window, Qt::Key_Return);
        QCOMPARE(w.table.character("hollis").value("level").toInt(), 4);

        // I asks the desktop for a sheet.
        QTest::keyClick(w.window, Qt::Key_I);
        QCOMPARE(picker.asked, 1);
        QTRY_VERIFY(w.backend.loading().isEmpty());
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }
    void windowBuildsACharacterFromTheKeyboard() {
        Window w;
        QVERIFY(w.window && QTest::qWaitForWindowExposed(w.window));
        w.window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(w.window));

        w.window->resize(1040, 720);
        QTest::keyClick(w.window, Qt::Key_N);
        QVERIFY(w.builder.active());
        // The class list gets the room beside the name, not a sliver of it.
        QTRY_VERIFY(item(w.window->contentItem(), "classList")
                    && item(w.window->contentItem(), "classList")->width() >= 300);
        // The name field has the keyboard; Enter leaves it for the class list.
        w.type("Pell");
        QTest::keyClick(w.window, Qt::Key_Return);
        QTest::keyClick(w.window, Qt::Key_Down);
        QTest::keyClick(w.window, Qt::Key_Return);
        QCOMPARE(w.builder.draft().value("className").toString(), QString("Barbarian"));
        QTest::keyClick(w.window, Qt::Key_Space);
        QCOMPARE(w.builder.stepName(), QString("species"));
        QTest::keyClick(w.window, Qt::Key_Return);
        QTest::keyClick(w.window, Qt::Key_Space);
        QTest::keyClick(w.window, Qt::Key_Return);
        QCOMPARE(w.builder.draft().value("background").toString(), QString("Acolyte"));
        QTest::keyClick(w.window, Qt::Key_Space);
        QCOMPARE(w.builder.stepName(), QString("abilities"));
        // Constitution's 13 trades up with Dexterity's 14.
        QTest::keyClick(w.window, Qt::Key_Down);
        QTest::keyClick(w.window, Qt::Key_Down);
        QTest::keyClick(w.window, Qt::Key_Right);
        QCOMPARE(w.builder.scores().value("con").toMap().value("base").toInt(), 14);
        QTest::keyClick(w.window, Qt::Key_Space);
        QCOMPARE(w.builder.stepName(), QString("bonuses"));
        QTest::keyClick(w.window, Qt::Key_Space);
        QCOMPARE(w.builder.stepName(), QString("bonuses"));  // not until the increases add up
        for (int i = 0; i < 3; ++i) {
            QTest::keyClick(w.window, Qt::Key_Right);
            QTest::keyClick(w.window, Qt::Key_Down);
        }
        QVERIFY(w.builder.bonusRule().value("valid").toBool());
        QTest::keyClick(w.window, Qt::Key_Space);
        QCOMPARE(w.builder.stepName(), QString("skills"));
        QTest::keyClick(w.window, Qt::Key_Return);
        QTest::keyClick(w.window, Qt::Key_Down);
        QTest::keyClick(w.window, Qt::Key_Return);
        QCOMPARE(w.builder.skillRule().value("chosen").toStringList().size(), 2);
        QTest::keyClick(w.window, Qt::Key_Space);
        QCOMPARE(w.builder.stepName(), QString("equipment"));
        QTest::keyClick(w.window, Qt::Key_Space);
        QCOMPARE(w.builder.stepName(), QString("review"));
        QTest::keyClick(w.window, Qt::Key_Space);
        QVERIFY(!w.builder.active());
        QCOMPARE(w.backend.character().value("name").toString(), QString("Pell"));
        QCOMPARE(w.backend.notice().value("kind").toString(), QString("created"));
        QCOMPARE(w.table.character("pell").value("equipment").toObject().value("weapons").toArray().size(), 2);
        QTRY_VERIFY(w.backend.loading().isEmpty());
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    void quittingMidLevelUpAsksFirst() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Table table;
        Backend backend(table.store(), table.helper());
        Builder builder(&backend);
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("builder", &builder);
        engine.load(QUrl("qrc:/Main.qml"));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        backend.startLevelUp();
        auto *dialog = window->findChild<QObject *>("quitDialog");
        QTest::keyClick(window, Qt::Key_Q);
        QTRY_VERIFY(dialog->property("opened").toBool());
        // Escape keeps going, which loses nothing.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(backend.leveling());
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(CharKeepTests)
#include "charkeep_tests.moc"
