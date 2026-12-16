#pragma once

#include <QObject>
#include <QStringList>
#include <QVariant>

// The app's own settings: keyboard or mouse mode, and the keys. Each action
// has an id, a default key, and the views it works in; a key can be changed
// to any other not taken by an action that works in one of the same views.
// Kept in the same ini file as the window's state:
//
//   [ui]   mouseMode=false
//   [keys] party=P, log=J, ...   (only those changed from the default)
//
// Arrows, Enter, Escape, Space, Delete, Backspace, Tab, + − and 1 to 9 are
// the app's fixed keys and can't be given to an action.
class Settings : public QObject {
    Q_OBJECT
    // Mouse mode: no key hints on buttons, and a ⋯ button on each row for
    // what can be done with it.
    Q_PROPERTY(bool mouseMode READ mouseMode WRITE setMouseMode NOTIFY changed)
    // Action id to its key, as Qt's portable text ("Ctrl+P").
    Q_PROPERTY(QVariantMap keys READ keys NOTIFY changed)
    // [{id, key, standard, views: [...], changed}], in the order they're listed.
    Q_PROPERTY(QVariantList actions READ actions NOTIFY changed)

public:
    explicit Settings(const QString &path, QObject *parent = nullptr);

    bool mouseMode() const { return m_mouseMode; }
    void setMouseMode(bool on);
    QVariantMap keys() const { return m_keys; }
    QVariantList actions() const;

    // "" when done, "fixed" for one of the fixed keys, "empty", or the id of
    // the action that already has the key in one of the same views.
    Q_INVOKABLE QString setKey(const QString &id, const QString &sequence);
    Q_INVOKABLE void resetKey(const QString &id);
    Q_INVOKABLE void resetKeys();
    // The key as it reads on screen, such as "Ctrl+P".
    Q_INVOKABLE QString keyText(const QString &id) const;
    // A key pressed, as setKey takes it: "" for a modifier on its own.
    Q_INVOKABLE static QString sequenceFrom(int key, int modifiers, const QString &text);

signals:
    void changed();

private:
    struct Action {
        QString id;
        QString key;
        QStringList views;
    };
    static const QList<Action> &table();
    static const Action *find(const QString &id);
    void save();
    bool clash() const;

    QString m_path;
    bool m_mouseMode = false;
    QVariantMap m_keys;
};
