#include "settings.h"

#include <QKeySequence>
#include <QSettings>

namespace {

// The window's views (Main.qml's `view`).
const QStringList kPages{"empty", "overview", "equipment", "features", "spells", "party", "log", "settings"};
const QStringList kEverywhere = kPages + QStringList{"wizard", "builder"};

QStringList pagesBut(const QStringList &left) {
    QStringList out = kPages;
    for (const QString &v : left)
        out.removeAll(v);
    return out;
}

// Keys the app keeps for itself: moving, choosing, going back, the main
// action, removing, and the resources' numbers.
bool fixedKey(const QKeySequence &sequence) {
    if (sequence.count() != 1)
        return true;
    const QKeyCombination combo = sequence[0];
    const Qt::Key key = combo.key();
    const Qt::KeyboardModifiers mods = combo.keyboardModifiers();
    static const QList<Qt::Key> fixed{Qt::Key_Up, Qt::Key_Down, Qt::Key_Left, Qt::Key_Right, Qt::Key_Return, Qt::Key_Enter,
                                      Qt::Key_Escape, Qt::Key_Space, Qt::Key_Delete, Qt::Key_Backspace, Qt::Key_Tab,
                                      Qt::Key_Backtab, Qt::Key_Plus, Qt::Key_Minus, Qt::Key_Equal};
    if (fixed.contains(key) && (mods & ~Qt::ShiftModifier) == Qt::NoModifier)
        return true;
    if (key >= Qt::Key_1 && key <= Qt::Key_9 && mods == Qt::NoModifier)
        return true;
    // Copy, paste, cut and select all stay what they are in text.
    static const QList<Qt::Key> editing{Qt::Key_C, Qt::Key_V, Qt::Key_X, Qt::Key_A};
    return mods == Qt::ControlModifier && editing.contains(key);
}

QString portable(const QString &sequence) {
    return QKeySequence(sequence, QKeySequence::PortableText).toString(QKeySequence::PortableText);
}

} // namespace

const QList<Settings::Action> &Settings::table() {
    static const QList<Action> actions{
        // Anywhere.
        {"help", "?", kEverywhere},
        {"quit", "Q", kEverywhere},
        {"characters", "C", kEverywhere},
        // The pages.
        {"equipment", "E", kPages},
        {"extras", "B", kPages},
        {"features", "F", kPages},
        {"spells", "M", kPages},
        {"party", "P", pagesBut({"equipment", "spells"})},
        {"log", "J", kPages},
        {"settings", "Ctrl+,", kPages},
        // The character.
        {"newCharacter", "N", kPages},
        {"addFromPdf", "I", kPages},
        {"pictures", "V", pagesBut({"features", "spells"})},
        {"longRest", "L", kPages},
        {"makeSheet", "S", kPages},
        {"writeSheet", "W", kPages},
        {"openSheet", "O", kPages},
        {"guide", "G", kPages},
        {"print", "Ctrl+P", kPages},
        {"share", "Ctrl+E", kPages},
        {"reference", "U", kPages},
        {"shortRest", "R", {"overview"}},
        {"hp", "H", {"overview", "party"}},
        {"xp", "X", {"overview"}},
        {"deathSave", "D", {"overview"}},
        {"conditions", "K", {"overview", "party"}},
        // On a page's list.
        {"add", "A", {"equipment", "features", "spells", "party", "log"}},
        {"search", "/", {"features", "spells", "wizard", "builder"}},
        {"filter", "V", {"features", "spells"}},
        {"proficient", "P", {"equipment"}},
        {"attune", "T", {"equipment"}},
        {"prepare", "P", {"spells"}},
        {"rollInitiative", "R", {"party"}},
        {"previousTurn", "Shift+Space", {"party"}},
        {"groupRoll", "D", {"party"}},
        {"concentration", "Z", {"party"}},
        {"restore", "Ctrl+Z", {"log"}},
        // Making a character and levelling up.
        {"rollAbilities", "R", {"builder"}},
        {"hpAverage", "A", {"wizard"}},
        {"hpRoll", "R", {"wizard"}},
        {"featToggle", "F", {"wizard"}},
    };
    return actions;
}

const Settings::Action *Settings::find(const QString &id) {
    for (const Action &a : table())
        if (a.id == id)
            return &a;
    return nullptr;
}

Settings::Settings(const QString &path, QObject *parent) : QObject(parent), m_path(path) {
    QSettings ini(m_path, QSettings::IniFormat);
    m_mouseMode = ini.value("ui/mouseMode", false).toBool();
    for (const Action &a : table())
        m_keys[a.id] = a.key;
    // Changed keys, as long as each is still one an action can have, and
    // none of them clash: otherwise the defaults.
    QVariantMap changed;
    ini.beginGroup("keys");
    for (const QString &id : ini.childKeys())
        changed[id] = ini.value(id);
    ini.endGroup();
    // All of them at once, as keys swapped between two actions only work
    // together; any clash, and the keys are the defaults again.
    for (auto it = changed.cbegin(); it != changed.cend(); ++it) {
        const QString key = portable(it.value().toString());
        if (!find(it.key()) || key.isEmpty() || fixedKey(QKeySequence(key, QKeySequence::PortableText)))
            continue;
        m_keys[it.key()] = key;
    }
    if (clash()) {
        for (const Action &a : table())
            m_keys[a.id] = a.key;
    }
}

bool Settings::clash() const {
    const QList<Action> &all = table();
    for (int i = 0; i < all.size(); ++i)
        for (int j = i + 1; j < all.size(); ++j)
            if (m_keys.value(all[i].id) == m_keys.value(all[j].id))
                for (const QString &view : all[i].views)
                    if (all[j].views.contains(view))
                        return true;
    return false;
}

void Settings::save() {
    QSettings ini(m_path, QSettings::IniFormat);
    ini.setValue("ui/mouseMode", m_mouseMode);
    ini.remove("keys");
    for (const Action &a : table())
        if (m_keys.value(a.id).toString() != a.key)
            ini.setValue("keys/" + a.id, m_keys.value(a.id));
    ini.sync();
    emit changed();
}

void Settings::setMouseMode(bool on) {
    if (on == m_mouseMode)
        return;
    m_mouseMode = on;
    save();
}

QVariantList Settings::actions() const {
    QVariantList out;
    for (const Action &a : table())
        out << QVariantMap{{"id", a.id}, {"key", m_keys.value(a.id)}, {"keyText", keyText(a.id)}, {"standard", a.key},
                           {"views", a.views}, {"changed", m_keys.value(a.id).toString() != a.key}};
    return out;
}

QString Settings::setKey(const QString &id, const QString &sequence) {
    const Action *action = find(id);
    if (!action)
        return QStringLiteral("unknown");
    const QString key = portable(sequence.trimmed());
    if (key.isEmpty())
        return QStringLiteral("empty");
    if (fixedKey(QKeySequence(key, QKeySequence::PortableText)))
        return QStringLiteral("fixed");
    for (const Action &other : table()) {
        if (other.id == id || m_keys.value(other.id).toString() != key)
            continue;
        for (const QString &view : action->views)
            if (other.views.contains(view))
                return other.id;
    }
    if (m_keys.value(id).toString() != key) {
        m_keys[id] = key;
        save();
    }
    return {};
}

void Settings::resetKey(const QString &id) {
    const Action *action = find(id);
    if (!action)
        return;
    // Back to the default, unless that's now another action's: then that
    // one goes back to its default too.
    const QString key = action->key;
    for (const Action &other : table())
        if (other.id != id && m_keys.value(other.id).toString() == key)
            for (const QString &view : action->views)
                if (other.views.contains(view)) {
                    m_keys[other.id] = other.key;
                    break;
                }
    m_keys[id] = key;
    save();
}

void Settings::resetKeys() {
    for (const Action &a : table())
        m_keys[a.id] = a.key;
    save();
}

QString Settings::keyText(const QString &id) const {
    return QKeySequence(m_keys.value(id).toString(), QKeySequence::PortableText).toString(QKeySequence::NativeText);
}

QString Settings::sequenceFrom(int key, int modifiers, const QString &text) {
    static const QList<int> alone{Qt::Key_Shift, Qt::Key_Control, Qt::Key_Alt, Qt::Key_Meta, Qt::Key_AltGr,
                                  Qt::Key_CapsLock, Qt::Key_NumLock, Qt::Key_unknown, 0};
    if (alone.contains(key))
        return {};
    Qt::KeyboardModifiers mods = Qt::KeyboardModifiers(modifiers) & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    // A symbol typed with Shift, such as ?, is the symbol: Shift is how
    // that keyboard reaches it.
    // Letters of any alphabet (Æ, Ø, Å, Ü, Ñ) keep Shift: Shift+Æ is its own key.
    const bool letter = key < 0x10000 && QChar(char16_t(key)).isLetter();
    if (!letter && key < 0x01000000 && text.size() == 1 && text.at(0).isPrint())
        mods &= ~Qt::ShiftModifier;
    return QKeySequence(QKeyCombination(mods, Qt::Key(key))).toString(QKeySequence::PortableText);
}
