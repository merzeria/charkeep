// Theme watching follows Omacut (MIT, David Heinemeier Hansson).
#include "theme.h"

#include <QDir>
#include <QEvent>
#include <QFile>
#include <QGuiApplication>
#include <QPalette>
#include <QStyleHints>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <cmath>

namespace {

// Without Omarchy: a dark surface and Omarchy's fallback yellow.
const QHash<QString, QColor> &fallbackColors() {
    static const QHash<QString, QColor> colors{
        {"accent", QColor("#FFD60A")},  {"background", QColor("#0e0e10")}, {"foreground", QColor("#e6e6e9")},
        {"selection", QColor("#3a3a40")}, {"muted", QColor("#5c5c66")},    {"red", QColor("#f7768e")},
        {"green", QColor("#9ece6a")},   {"yellow", QColor("#e0af68")},     {"orange", QColor("#ff9e64")},
        {"blue", QColor("#7aa2f7")},    {"magenta", QColor("#bb9af7")},    {"cyan", QColor("#7dcfff")},
    };
    return colors;
}

// Older and hand-made themes name some colors differently. Each key takes the
// first of its other names the theme has, in the order omarchy-theme-color
// (Omarchy's full resolver) tries them.
const QList<QStringList> &aliases() {
    static const QList<QStringList> aliases{
        {"background", "bg", "color0"}, {"foreground", "fg", "color7"}, {"red", "color1"},
        {"green", "color2"}, {"yellow", "color3"}, {"blue", "color4"}, {"magenta", "color5", "purple"},
        {"cyan", "color6"}, {"muted", "color8", "dark_foreground"},
        {"selection", "selection_background", "color8", "background"}, {"orange", "yellow"},
    };
    return aliases;
}

double luminance(const QColor &c) {
    auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    return .2126 * linear(c.redF()) + .7152 * linear(c.greenF()) + .0722 * linear(c.blueF());
}

} // namespace

Theme::Theme(const QString &directory, QObject *parent, const QString &hyprctl, const QString &hyprlandEvents,
             const QString &ryokuColors, bool followSystem)
    : QObject(parent),
      m_directory(directory.isEmpty() ? QDir::homePath() + "/.local/state/omarchy/current" : directory) {
    // Where a palette may come from, first one found wins: Omarchy's current
    // theme, then Ryoku's (which writes the same colors.toml format), and
    // failing both the system's own colors. Tests give their own folders and
    // only ask for the system when they want it.
    m_sources << m_directory + "/theme/colors.toml";
    // A Flatpak's XDG_CACHE_HOME is its own; Ryoku writes the user's.
    const QString cache = qEnvironmentVariableIsEmpty("XDG_CACHE_HOME") || qEnvironmentVariableIsSet("FLATPAK_ID")
                              ? QDir::homePath() + "/.cache"
                              : qEnvironmentVariable("XDG_CACHE_HOME");
    if (!ryokuColors.isEmpty())
        m_sources << ryokuColors;
    else if (directory.isEmpty())
        m_sources << cache + "/ryoku/nomarchy-colors.toml";
    m_followSystem = (directory.isEmpty() || followSystem) && qGuiApp;

    m_debounce.setSingleShot(true);
    m_debounce.setInterval(80);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_debounce, &QTimer::timeout, this, &Theme::reload);

    // Corners follow Hyprland's effective rounding, which themes and personal
    // overrides can both set, so ask hyprctl rather than reading its config.
    // Without Hyprland the corners stay sharp, like Omarchy's default.
    const bool hyprland = directory.isEmpty() && !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE");
    m_hyprctl = !hyprctl.isEmpty() ? hyprctl : hyprland ? QStandardPaths::findExecutable("hyprctl") : QString();
    m_roundingTimeout.setSingleShot(true);
    m_roundingTimeout.setInterval(500);
    connect(&m_roundingTimeout, &QTimer::timeout, &m_roundingProcess, &QProcess::kill);
    connect(&m_roundingProcess, &QProcess::errorOccurred, this, [this] { m_roundingTimeout.stop(); });
    connect(&m_roundingProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_roundingTimeout.stop();
        const auto value = QJsonDocument::fromJson(m_roundingProcess.readAllStandardOutput()).object().value("int");
        if (code == 0 && status == QProcess::NormalExit && value.isDouble() && value.toInt(-1) >= 0
            && value.toInt() != m_radius) {
            m_radius = value.toInt();
            emit changed();
        }
        if (m_roundingAgain) {
            m_roundingAgain = false;
            refreshRounding();
        }
    });

    // Hyprland announces a reload on its event socket once the new values are
    // in effect (a theme switch, the user's own config), so ask again then
    // rather than polling.
    const QString events = !hyprlandEvents.isEmpty() ? hyprlandEvents
                         : hyprland ? qEnvironmentVariable("XDG_RUNTIME_DIR") + "/hypr/"
                                          + qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE") + "/.socket2.sock"
                                    : QString();
    connect(&m_events, &QLocalSocket::readyRead, this, [this] {
        while (m_events.canReadLine())
            if (m_events.readLine().startsWith("configreloaded>>"))
                refreshRounding();
    });
    // Asked again on every connection, since a reload may have come between.
    connect(&m_events, &QLocalSocket::connected, this, [this] {
        m_reconnect.setInterval(1000);
        refreshRounding();
    });
    // A socket that can't be reached or drops is tried again, less often each time.
    m_reconnect.setSingleShot(true);
    m_reconnect.setInterval(1000);
    connect(&m_events, &QLocalSocket::disconnected, &m_reconnect, qOverload<>(&QTimer::start));
    connect(&m_events, &QLocalSocket::errorOccurred, &m_reconnect, qOverload<>(&QTimer::start));
    connect(&m_reconnect, &QTimer::timeout, this, [this, events] {
        m_reconnect.setInterval(std::min(m_reconnect.interval() * 2, 60000));
        m_events.abort();
        m_events.connectToServer(events, QIODevice::ReadOnly);
    });
    if (!events.isEmpty())
        m_events.connectToServer(events, QIODevice::ReadOnly);
    refreshRounding();
    if (m_followSystem) {
        connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
            if (m_system)
                reload();
        });
        // A new accent color arrives as a palette change.
        qGuiApp->installEventFilter(this);
    }
    reload();
}

bool Theme::eventFilter(QObject *watched, QEvent *event) {
    if (m_system && watched == qGuiApp && event->type() == QEvent::ApplicationPaletteChange)
        reload();
    return QObject::eventFilter(watched, event);
}

// The desktop's own light or dark mode and accent. A desktop that doesn't say
// (Qt reports Unknown) is judged by how light its window color is.
Theme::Palette Theme::currentSystemPalette() {
    const auto scheme = QGuiApplication::styleHints()->colorScheme();
    const bool light = scheme == Qt::ColorScheme::Unknown ? QGuiApplication::palette().color(QPalette::Window).lightness() > 128
                                                          : scheme == Qt::ColorScheme::Light;
    return systemPalette(light, QGuiApplication::palette().color(QPalette::Accent));
}

Theme::Palette Theme::systemPalette(bool light, const QColor &accent) {
    Palette palette;
    palette.light = light;
    // Windows 11's mica-like neutrals, and its status colors for each mode.
    palette.colors = light ? QHash<QString, QColor>{
        {"background", QColor("#f3f3f3")}, {"foreground", QColor("#1b1b1b")}, {"selection", QColor("#d9d9d9")},
        {"muted", QColor("#8a8a8a")},      {"red", QColor("#c42b1c")},        {"green", QColor("#0f7b0f")},
        {"yellow", QColor("#9d5d00")},     {"orange", QColor("#c75000")},     {"blue", QColor("#005fb8")},
        {"magenta", QColor("#8764b8")},    {"cyan", QColor("#007b83")},
    } : QHash<QString, QColor>{
        {"background", QColor("#202020")}, {"foreground", QColor("#f3f3f3")}, {"selection", QColor("#3d3d3d")},
        {"muted", QColor("#6e6e6e")},      {"red", QColor("#ff99a4")},        {"green", QColor("#6ccb5f")},
        {"yellow", QColor("#fce100")},     {"orange", QColor("#f7630c")},     {"blue", QColor("#60cdff")},
        {"magenta", QColor("#d6a8ff")},    {"cyan", QColor("#00d0d0")},
    };
    // Without an accent (older Windows), Windows' default blue.
    QColor a = accent.isValid() && accent.alpha() > 0 ? accent : QColor(light ? "#005fb8" : "#60cdff");
    // Windows uses a lighter shade of the accent on dark surfaces, and a
    // deeper one on light, so it reads either way.
    if (!light && luminance(a) < .2)
        a = a.lighter(150);
    if (light && luminance(a) > .5)
        a = a.darker(140);
    palette.colors.insert("accent", a);
    return palette;
}

Theme::~Theme() {
    // Nothing reconnects or asks again while the members go.
    m_events.disconnect();
    m_roundingProcess.disconnect();
    if (m_roundingProcess.state() != QProcess::NotRunning) {
        m_roundingProcess.kill();
        m_roundingProcess.waitForFinished(1000);
    }
}

void Theme::refreshRounding() {
    if (m_hyprctl.isEmpty())
        return;
    // A query still running may have read the value from before the reload.
    if (m_roundingProcess.state() != QProcess::NotRunning) {
        m_roundingAgain = true;
        return;
    }
    m_roundingProcess.start(m_hyprctl, {"-j", "getoption", "decoration:rounding"});
    m_roundingTimeout.start();
}

// Every `key = "#rrggbb"` in a colors.toml, quoted or bare, with or without a
// trailing comment, and whether the theme is light: its `mode`, a light.mode
// file beside it, or failing both a light background, as Omarchy decides it.
Theme::Palette Theme::readThemeColors(const QString &path) {
    Palette palette;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return palette;
    static const QRegularExpression entry(R"re(^\s*([a-z0-9_]+)\s*=\s*(["']?)(#[0-9a-fA-F]{6}|light|dark)\2\s*(#.*)?$)re");
    QHash<QString, QString> modes;
    while (!file.atEnd()) {
        const auto match = entry.match(QString::fromUtf8(file.readLine()).trimmed());
        if (!match.hasMatch())
            continue;
        const QString key = match.captured(1), value = match.captured(3);
        if (value.startsWith('#'))
            palette.colors.insert(key, QColor(value));
        else
            modes.insert(key, value);
    }
    for (const QStringList &names : aliases())
        for (const QString &name : names.mid(1))
            if (!palette.colors.contains(names.first()) && palette.colors.contains(name))
                palette.colors.insert(names.first(), palette.colors.value(name));

    QString mode = modes.value("mode", modes.value("theme_type"));
    if (mode.isEmpty() && QFileInfo::exists(QFileInfo(path).absolutePath() + "/light.mode"))
        mode = "light";
    if (mode.isEmpty() && palette.colors.contains("background")) {
        const QColor background = palette.colors.value("background");
        mode = background.red() + background.green() + background.blue() > 382 ? "light" : "dark";
    }
    palette.light = mode == "light";
    return palette;
}

QColor Theme::color(const QString &key) const {
    if (const auto it = m_colors.constFind(key); it != m_colors.constEnd())
        return *it;
    return fallbackColors().value(key, fallbackColors().value("foreground"));
}

QVariantMap Theme::colors() const {
    QVariantMap colors;
    for (auto it = fallbackColors().begin(); it != fallbackColors().end(); ++it)
        colors.insert(it.key(), it.value());
    for (auto it = m_colors.begin(); it != m_colors.end(); ++it)
        colors.insert(it.key(), it.value());
    return colors;
}

// Black or white, whichever reads on the accent (WCAG relative luminance).
QColor Theme::accentForeground() const {
    return luminance(accent()) > .179 ? QColor("black") : QColor("white");
}

void Theme::reload() {
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty())
        m_watcher.removePaths(paths);

    // A theme switch replaces symlinks and files, so watch the parents too and
    // re-arm after every change. Watching the nearest existing ancestor means
    // installing Omarchy later works without restarting the app.
    QString ancestor = m_directory;
    while (!QFileInfo::exists(ancestor) && ancestor != "/")
        ancestor = QFileInfo(ancestor).absolutePath();
    QStringList candidates{ancestor, QFileInfo(ancestor).absolutePath(), m_directory,
                           m_directory + "/theme", m_directory + "/theme/colors.toml"};
    // The other sources: their folder and file, or the nearest folder that
    // exists, so a theme that appears later is noticed.
    for (const QString &source : m_sources.mid(1)) {
        const QString folder = QFileInfo(source).absolutePath();
        QString nearest = folder;
        while (!QFileInfo::exists(nearest) && nearest != "/")
            nearest = QFileInfo(nearest).absolutePath();
        candidates << nearest << folder << source;
    }
    candidates.removeDuplicates();
    for (const auto &path : candidates)
        if (QFileInfo::exists(path))
            m_watcher.addPath(path);

    Palette palette;
    for (const QString &source : m_sources) {
        palette = readThemeColors(source);
        if (!palette.colors.isEmpty())
            break;
    }
    m_system = palette.colors.isEmpty() && m_followSystem;
    if (m_system)
        palette = currentSystemPalette();
    // Corners: Hyprland's when it is there, else a desktop's small ones when
    // following the system, else sharp.
    if (m_hyprctl.isEmpty())
        m_radius = m_system ? 4 : 0;
    const bool light = palette.colors.isEmpty() ? false : palette.light;
    if (palette.colors != m_colors || light != m_light) {
        m_colors = palette.colors;
        m_light = light;
        emit changed();
    }
}
