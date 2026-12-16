import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The session log: what happened at the table, newest session first, as the
// app saw it happen (damage, healing, XP, levels, conditions, rests, spells,
// resources, fights) with notes of the player's own. A session is a run of
// play with no break of eight hours, or one begun by hand.
Item {
    id: page
    objectName: "sessionsView"

    readonly property var log: backend.sessionLog
    // "" for everyone, or a character's id.
    property string only: ""
    property int selected: 0
    // The session whose title is being typed, by its start.
    property string titling: ""
    readonly property bool asking: false
    readonly property var row: rows[selected] || ({})

    // A row for each session's title and each of its entries.
    readonly property var rows: {
        const out = []
        for (const s of log.sessions) {
            const entries = s.entries.filter(function (e) { return page.only === "" || !e.id || e.id === page.only })
            out.push({ kind: "session", session: s, count: entries.length })
            for (const e of entries)
                out.push({ kind: "entry", entry: e, session: s })
        }
        return out
    }
    onRowsChanged: selected = Math.max(0, Math.min(selected, rows.length - 1))

    function move(by) {
        if (rows.length === 0) return
        selected = Math.max(0, Math.min(rows.length - 1, selected + by))
        list.positionViewAtIndex(selected, ListView.Contain)
    }
    // The window's Enter: a title for the highlighted session.
    function choose() { editTitle() }
    function editTitle() {
        if (row.session) titling = row.session.start
    }
    // Saving rebuilds the list, and the field with it: done last.
    function saveTitle(start, text) {
        titling = ""
        log.setTitle(start, text)
    }
    function focusNote() { noteField.forceActiveFocus() }
    function leaveSearch() { titling = "" }
    function remove() {
        if (row.kind === "entry") log.remove(row.entry.n)
    }
    // The highlighted line's menu: the ⋯ button or a right-click.
    function rowActions() {
        if (row.kind === "session")
            return [{ text: qsTr("Give it a title") + win.fixedHint("Enter"), run: editTitle },
                    { text: qsTr("Copy session"), run: copySession }]
        if (row.kind === "entry")
            return [{ text: qsTr("Remove the line") + win.fixedHint("Del"), run: remove }]
        return []
    }
    function copySession() {
        const s = row.session || (log.sessions.length > 0 ? log.sessions[0] : null)
        if (!s) return
        const lines = [sessionTitle(s) + " · " + dateText(s.start)]
        for (const e of s.entries)
            if (page.only === "" || !e.id || e.id === page.only)
                lines.push(timeText(e.t) + "  " + say(e))
        backend.copyText(lines.join("\n"))
        copied.restart()
    }

    function sessionTitle(s) {
        return s.title ? qsTr("Session %1: %2").arg(s.number).arg(s.title) : qsTr("Session %1").arg(s.number)
    }
    function dateText(t) {
        return new Date(Number(t)).toLocaleDateString(Qt.locale(translator.language), Locale.LongFormat)
    }
    function timeText(t) {
        return new Date(Number(t)).toLocaleTimeString(Qt.locale(translator.language), Locale.ShortFormat)
    }
    // An entry in words.
    function say(e) {
        const who = e.name || ""
        switch (e.kind) {
        case "damage": return e.current === 0 ? qsTr("%1 took %2 damage and dropped to 0 hit points").arg(who).arg(e.amount)
                                              : qsTr("%1 took %2 damage (%3 of %4 left)").arg(who).arg(e.amount).arg(e.current).arg(e.max)
        case "heal": return qsTr("%1 regained %2 hit points (%3 of %4)").arg(who).arg(e.amount).arg(e.current).arg(e.max)
        case "temp": return qsTr("%1 got %2 temporary hit points").arg(who).arg(e.amount)
        case "maxHp": return qsTr("%1's hit point maximum is now %2").arg(who).arg(e.max)
        case "xp": return e.amount >= 0 ? qsTr("%1 gained %2 XP (%3 in all)").arg(who).arg(e.amount).arg(e.total)
                                       : qsTr("%1 lost %2 XP (%3 in all)").arg(who).arg(-e.amount).arg(e.total)
        case "level": return qsTr("%1 reached level %2").arg(who).arg(e.level)
        case "condition": return e.on ? qsTr("%1 is %2").arg(who).arg(e.condition) : qsTr("%1 is no longer %2").arg(who).arg(e.condition)
        case "exhaustion": return e.level > 0 ? qsTr("%1's exhaustion is now level %2").arg(who).arg(e.level)
                                              : qsTr("%1 is no longer exhausted").arg(who)
        case "rest":
            if (e.long) return qsTr("%1 took a long rest").arg(who)
            return e.dice > 0 ? qsTr("%1 took a short rest, spending %Ln hit dice for %2 hit points", "", e.dice).arg(who).arg(e.healed)
                              : qsTr("%1 took a short rest").arg(who)
        case "cast": return e.slot > 0 ? qsTr("%1 cast %2 with a level %3 slot").arg(who).arg(e.spell).arg(e.slot)
                          : e.slot < 0 ? qsTr("%1 cast %2 with a pact slot").arg(who).arg(e.spell)
                          : qsTr("%1 cast %2 as a ritual").arg(who).arg(e.spell)
        case "resource": return qsTr("%1 used %2").arg(who).arg(e.resource)
        case "fight": return qsTr("A fight with %1 ended after %Ln rounds: %2 of %3 defeated", "", e.rounds)
                             .arg(e.monsters).arg(e.defeated).arg(e.total)
        case "note": return e.text
        }
        return ""
    }
    function icon(kind) {
        return ({ damage: "−", heal: "+", temp: "+", maxHp: "♥", xp: "★", level: "▲", condition: "•", exhaustion: "•",
                  rest: "☾", cast: "✦", resource: "•", fight: "⚔", note: "✎" })[kind] || "•"
    }

    Timer { id: copied; interval: 2000 }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        // Title and buttons side by side, or the buttons under the title
        // when the page is narrow.
        GridLayout {
            Layout.fillWidth: true
            columns: page.width < 760 ? 1 : 2
            columnSpacing: 10
            rowSpacing: 6
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: qsTr("Session log")
                font.pixelSize: 28
                font.bold: true
                elide: Text.ElideRight
            }
            Flow {
            // As wide as the buttons in one row.
            readonly property real rowWidth: {
                let w = 0, n = 0
                for (const c of children) if (c.visible) { w += c.implicitWidth; n++ }
                return w + Math.max(0, n - 1) * spacing
            }
            Layout.fillWidth: page.width < 760
            Layout.preferredWidth: page.width < 760 ? -1 : rowWidth
            Layout.alignment: Qt.AlignVCenter
            spacing: 10
            Pill {
                visible: backend.characters.length > 1 && backend.current >= 0
                text: qsTr("Everyone")
                on: page.only === ""
                onClicked: page.only = ""
            }
            Pill {
                visible: backend.characters.length > 1 && backend.current >= 0
                text: backend.character.name || ""
                on: page.only !== ""
                onClicked: page.only = backend.character.id || ""
            }
            Button {
                objectName: "copySessionButton"
                visible: log.sessions.length > 0
                text: copied.running ? qsTr("Copied") : qsTr("Copy session")
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: page.copySession()
            }
            Button {
                objectName: "newSessionButton"
                text: qsTr("New session")
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: { log.startSession(); page.selected = 0 }
            }
            }
        }

        ListView {
            id: list
            objectName: "sessionList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: page.rows
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { }

            delegate: Rectangle {
                id: line
                required property var modelData
                required property int index
                readonly property bool header: modelData.kind === "session"
                width: ListView.view.width - 12
                height: header ? headerColumn.implicitHeight + (index > 0 ? 30 : 14) : Math.max(32, entryRow.implicitHeight + 10)
                radius: Math.min(4, theme.radius)
                color: index === page.selected ? theme.colors.selection : "transparent"
                TapHandler { onTapped: page.selected = line.index; onDoubleTapped: { page.selected = line.index; page.editTitle() } }
                TapHandler { acceptedButtons: Qt.RightButton; onTapped: lineMenu.open(true) }
                RowMenu {
                    id: lineMenu
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: line.header ? 8 : (parent.height - height) / 2
                    anchors.rightMargin: 4
                    onOpening: page.selected = line.index
                    actions: page.rowActions
                }

                // A session: its number, title and day.
                ColumnLayout {
                    id: headerColumn
                    visible: line.header
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    anchors.bottomMargin: 6
                    spacing: 2
                    Label {
                        visible: page.titling !== (line.modelData.session || {}).start
                        Layout.fillWidth: true
                        text: line.header ? page.sessionTitle(line.modelData.session) : ""
                        textFormat: Text.PlainText
                        font.pixelSize: 18
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    TextField {
                        id: titleField
                        objectName: "sessionTitleField"
                        visible: line.header && page.titling === line.modelData.session.start
                        Layout.fillWidth: true
                        placeholderText: qsTr("A title for session %1").arg(line.header ? line.modelData.session.number : 0)
                        Material.roundedScale: theme.radius
                        onVisibleChanged: if (visible) { text = line.modelData.session.title || ""; forceActiveFocus() }
                        Keys.onReturnPressed: page.saveTitle(line.modelData.session.start, text)
                        Keys.onEnterPressed: page.saveTitle(line.modelData.session.start, text)
                        Keys.onEscapePressed: page.titling = ""
                        onActiveFocusChanged: if (!activeFocus && visible) page.titling = ""
                    }
                    Label {
                        Layout.fillWidth: true
                        text: line.header ? page.dateText(line.modelData.session.start)
                                            + (line.modelData.count === 0 ? "  ·  " + qsTr("nothing yet") : "") : ""
                        color: win.subtle
                        elide: Text.ElideRight
                    }
                }

                // An entry: when, and what.
                RowLayout {
                    id: entryRow
                    visible: !line.header
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10 + lineMenu.width
                    spacing: 12
                    Label {
                        Layout.preferredWidth: 54
                        text: line.header ? "" : page.timeText(line.modelData.entry.t)
                        color: win.subtle
                        font.pixelSize: 12
                    }
                    Label {
                        Layout.preferredWidth: 16
                        horizontalAlignment: Text.AlignHCenter
                        text: line.header ? "" : page.icon(line.modelData.entry.kind)
                        color: line.header ? win.subtle
                               : line.modelData.entry.kind === "damage" ? (theme.colors.red || theme.accent)
                               : line.modelData.entry.kind === "note" ? win.subtle : theme.accent
                        font.bold: true
                    }
                    Label {
                        Layout.fillWidth: true
                        text: line.header ? "" : page.say(line.modelData.entry)
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        font.italic: !line.header && line.modelData.entry.kind === "note"
                    }
                }
            }

            Label {
                anchors.centerIn: parent
                width: Math.min(parent.width - 40, 480)
                visible: list.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: (win.mouseMode ? qsTr("Nothing yet. Damage and healing, XP, levels, conditions, rests, spells and fights are written here as they happen, from the app and the bar plugin alike. Write a note of your own below.") : qsTr("Nothing yet. Damage and healing, XP, levels, conditions, rests, spells and fights are written here as they happen, from the app and the bar plugin alike. %1 writes a note of your own.").arg(win.k("add")))
                color: win.subtle
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: log.canRestore
            spacing: 12
            Label {
                Layout.fillWidth: true
                text: qsTr("The line is removed.")
                color: win.subtle
                elide: Text.ElideRight
            }
            Button {
                objectName: "restoreLineButton"
                text: (qsTr("Put it back") + win.hint("restore"))
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: log.restore()
            }
        }

        // A note of the player's own.
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            TextField {
                id: noteField
                objectName: "sessionNoteField"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                placeholderText: (qsTr("Write what happened") + win.hint("add"))
                Material.roundedScale: theme.radius
                Keys.onReturnPressed: { if (page.log.note(text)) { text = ""; page.selected = 0; list.positionViewAtBeginning() } }
                Keys.onEnterPressed: { if (page.log.note(text)) { text = ""; page.selected = 0; list.positionViewAtBeginning() } }
                Keys.onEscapePressed: { text = ""; list.forceActiveFocus() }
            }
            Label {
                visible: page.width >= 760
                text: (win.mouseMode ? "" : qsTr("Enter titles a session · Delete removes a line"))
                color: win.subtle
                font.pixelSize: 12
            }
        }
    }
}
