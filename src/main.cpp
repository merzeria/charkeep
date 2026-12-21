// charkeep — level up D&D characters step by step, and write each level to
// their PDF sheet. `charkeep <id>` opens with that character selected.

#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QWindow>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>

#include "backend.h"
#include "updates.h"
#ifdef Q_OS_WIN
#include "winassoc.h"
#endif
#include "builder.h"
#include "theme.h"
#include "singleinstance.h"
#include "translator.h"

#ifdef Q_OS_WIN
#include "winfilepicker.h"
using NativeFilePicker = WinFilePicker;
#else
#include "portalfilepicker.h"
using NativeFilePicker = PortalFilePicker;
#endif

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("charkeep");
    app.setApplicationVersion(QStringLiteral(CHARKEEP_VERSION));

    // Matches the window to charkeep.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    // A Flatpak's desktop file is named for its app id.
    app.setDesktopFileName(qEnvironmentVariableIsSet("FLATPAK_ID") ? qEnvironmentVariable("FLATPAK_ID") : QStringLiteral("charkeep"));
    app.setWindowIcon(QIcon::fromTheme("charkeep", QIcon(":/charkeep.svg")));

    QQuickStyle::setStyle("Material");

    // On Linux the app takes the desktop's font; on Windows it brings Inter.
    // Only the family is set, so each control keeps the Material style's
    // own text size.
    QFont font;
#ifdef Q_OS_WIN
    QFontDatabase::addApplicationFont(":/fonts/Inter-Regular.ttf");
    QFontDatabase::addApplicationFont(":/fonts/Inter-Bold.ttf");
    font.setFamilies({QStringLiteral("Inter")});
    QGuiApplication::setFont(font);
#endif

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Backend backend;
    NativeFilePicker picker;
    backend.setFilePicker(&picker);
    Builder builder(&backend);

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("builder", &builder);
    // The bar plugin opens the app on the character it's showing; a window
    // that's already open takes the character instead of a second window.
    // Or a shared character's file, opened with a double-click.
    const QString argument = app.arguments().value(1);
    const QString shared = Backend::sharedFile(argument);
    const QString startId = shared.isEmpty() ? argument : QString();
    const bool looking = qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT");
    SingleInstance instance(backend.storePath());
    if (!looking) {
        if (instance.handOff(shared.isEmpty() ? startId : shared))
            return 0;
        instance.listen();
    }
    if (!startId.isEmpty())
        backend.selectId(startId);
#ifdef Q_OS_WIN
    // .charkeep files open here when double-clicked, wherever the folder
    // with CharKeep.exe has been put.
    if (!looking)
        registerFileType();
#endif

    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    if (!shared.isEmpty())
        QTimer::singleShot(0, &backend, [&backend, shared] { backend.openArgument(shared); });
    if (!looking) {
        backend.startAutoBackups();
        backend.updates()->start();
        backend.refreshOldStats();
    }
    // A new data folder: the app starts again on it, on the same character.
    // The new one listens under the new folder's name, so it doesn't hand
    // itself back to this one.
    QObject::connect(&backend, &Backend::restartWanted, &app, [&] {
        const QString id = backend.character().value("id").toString();
        QProcess::startDetached(QCoreApplication::applicationFilePath(), id.isEmpty() ? QStringList() : QStringList{id});
        QCoreApplication::quit();
    });
    QObject::connect(&instance, &SingleInstance::messageReceived, &app, [&](const QString &id) {
        // Not while a character is being built: that would leave it.
        if (!id.isEmpty() && !builder.active() && !backend.openArgument(id))
            backend.selectId(id);
        if (auto *window = qobject_cast<QWindow *>(engine.rootObjects().constFirst())) {
            window->show();
            window->raise();
            window->requestActivate();
        }
    });
    // The Material style chooses its own font unless the window has one.
    if (!font.families().isEmpty())
        engine.rootObjects().constFirst()->setProperty("font", font);

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
