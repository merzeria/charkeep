import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The character's spells, by level, with the slots to cast them. The sheet's
// spells (a D&D Beyond export's, with what each column says), or the
// builder's for a character made here, then any added here. What a spell does
// is looked up on the wiki when it's highlighted. A class that prepares its
// spells (a cleric, a wizard) marks which are prepared today.
Item {
    id: page

    readonly property var c: backend.character
    readonly property string pdf: c.pdf || ""
    readonly property bool current: pdf !== "" && backend.spellbookPdf === pdf
    readonly property bool reading: backend.loading.indexOf("spellbook") >= 0
    readonly property var extras: c.extras || ({})
    readonly property var book: extras.spellbook || ({})
    readonly property var derived: backend.derived
    readonly property var slotInfo: derived.spellSlots || ({})
    readonly property var slots: slotInfo.slots || []
    readonly property var pact: slotInfo.pact || null
    readonly property bool prepares: slotInfo.prepares === true
    property string query: ""
    property int selected: 0
    property bool onlyPrepared: false
    // What the last cast did, said under the list.
    property string note: ""
    readonly property bool asking: castDialog.opened || addDialog.opened
    readonly property var row: rows[selected] || ({})

    // How the character casts, a line for each casting class: the sheet's,
    // or the app's numbers.
    readonly property var castings: {
        const sheet = current ? (backend.spellbook.casting || []) : []
        if (sheet.length > 0)
            return sheet
        const out = []
        for (const own of derived.castings || [])
            out.push({ class: own.class, ability: own.ability, dc: String(own.dc), attack: (own.attack >= 0 ? "+" : "") + own.attack })
        return out
    }
    readonly property bool severalClasses: (derived.classes || []).length > 1
    // The classes that prepare their spells; the others' are always ready.
    readonly property var preparers: ["cleric", "druid", "wizard", "paladin", "artificer"]
    function classKey(name) {
        const text = String(name || "").toLowerCase()
        for (const k of ["barbarian", "bard", "cleric", "druid", "fighter", "monk", "paladin", "ranger", "rogue", "sorcerer", "warlock", "wizard", "artificer"])
            if (new RegExp("\\b" + k + "\\b").test(text)) return k
        return ""
    }
    // The character's classes a spell is cast through: the sheet's source
    // ("Wizard", "Cleric (Always Prepared)"), the one it was added for, or
    // the classes whose lists have it; the first class when nothing says.
    function classesOf(s) {
        if (s.class) return [classKey(s.class)]
        const n = String(s.name).toLowerCase()
        const found = backend.classSpells.find(function (x) { return String(x.name).toLowerCase() === n })
        if (found && found.classes && found.classes.length > 0)
            return found.classes.map(classKey)
        return [classKey(c.className)]
    }
    function needsPreparing(s) {
        if (!severalClasses) return prepares
        return classesOf(s).some(function (k) { return preparers.indexOf(k) >= 0 })
    }

    // Every spell the character has, before the search: {spell, from, index}.
    readonly property var all: {
        const out = []
        // A spell known by name only: its level from the class's list, or
        // from its page on the wiki ("1st-level", "Level 1", "cantrip").
        const levelOf = function (name) {
            const n = String(name).toLowerCase()
            const found = backend.classSpells.find(function (s) { return String(s.name).toLowerCase() === n })
            if (found)
                return found.level
            const kind = (backend.spellTexts[n] || {}).kind || ""
            const m = /(\d)(st|nd|rd|th)?[- ]level|level (\d)/i.exec(kind)
            if (m)
                return parseInt(m[1] || m[3])
            if (/cantrip/i.test(kind))
                return 0
            // Not from inside this binding: looking it up changes what it reads.
            Qt.callLater(backend.loadSpell, String(name))
            return -1
        }
        if (current) {
            for (const s of backend.spellbook.spells || [])
                out.push({ spell: s, from: "sheet" })
        } else if (pdf === "") {
            // Made in Character Keeper: the builder's choices, then the names the
            // level-ups added.
            const seen = []
            for (const s of (c.build || {}).spells || []) {
                seen.push(String(s.name).toLowerCase())
                out.push({ spell: s, from: "build" })
            }
            for (const name of c.spells || []) {
                if (seen.indexOf(String(name).toLowerCase()) >= 0)
                    continue
                seen.push(String(name).toLowerCase())
                out.push({ spell: { name: String(name), level: levelOf(name) }, from: "build" })
            }
        }
        const own = book.own || []
        for (let i = 0; i < own.length; i++)
            out.push({ spell: own[i], from: "own", index: i })
        return out
    }

    function alwaysPrepared(s) { return /always prepared/i.test(s.class || "") }
    // The spells prepared today: the player's choice once made, or else what
    // the sheet marks (P).
    readonly property var chosen: {
        // A list from C++, which Array.isArray doesn't count as one.
        const list = book.prepared
        if (list !== undefined && list !== null) {
            const out = []
            for (let i = 0; i < list.length; i++)
                out.push(String(list[i]).toLowerCase())
            return out
        }
        return all.filter(function (e) { return e.spell.prepared === "P" && !alwaysPrepared(e.spell) })
                  .map(function (e) { return String(e.spell.name).toLowerCase() })
    }
    function isPrepared(s) {
        return !needsPreparing(s) || s.level === 0 || alwaysPrepared(s) || chosen.indexOf(String(s.name).toLowerCase()) >= 0
    }
    readonly property int preparedCount: all.filter(function (e) {
        return e.spell.level > 0 && !alwaysPrepared(e.spell) && chosen.indexOf(String(e.spell.name).toLowerCase()) >= 0
    }).length

    function levelTitle(level) {
        return level === 0 ? qsTr("Cantrips") : level > 0 ? qsTr("Level %1").arg(level) : qsTr("Level unknown")
    }
    function textOf(s) { return backend.spellTexts[String(s.name).replace(/\s*[\[(].*$/, "").toLowerCase()] || null }
    // D&D Beyond's short casting times.
    function timeText(t) {
        return String(t || "").replace(/^1A\b/, qsTr("Action")).replace(/^1BA\b/, qsTr("Bonus action"))
                              .replace(/^1R\b/, qsTr("Reaction"))
    }
    // A sheet's notes, less the duration and components shown already:
    // "1/LR, D: 1m, V/S/M" says it's free once a long rest.
    function notesText(s) {
        return String(s.notes || "").split(/,\s*/).filter(function (part) {
            return part !== "" && !/^D:/.test(part) && !/^[VSM](\/[VSM])*$/.test(part)
                && String(s.range || "").indexOf(part) < 0
        }).join(", ")
    }
    function ritual(s) { return /\[R\]|\(ritual\)/i.test(s.name) }
    function plainName(s) { return String(s.name).replace(/\s*\[[^\]]*\]\s*$/, "") }

    // A row for each level's title and each spell, with the search applied.
    readonly property var rows: {
        const out = []
        const q = query.trim().toLowerCase()
        const has = function (text) { return String(text || "").toLowerCase().indexOf(q) >= 0 }
        const list = all.filter(function (e) {
            if (page.onlyPrepared && !page.isPrepared(e.spell))
                return false
            if (q === "")
                return true
            const t = page.textOf(e.spell)
            return has(e.spell.name) || has(e.spell.notes) || has(e.spell.school) || (t !== null && has(t.text))
        })
        const levels = []
        for (const e of list)
            if (levels.indexOf(e.spell.level) < 0) levels.push(e.spell.level)
        levels.sort(function (a, b) { return (a < 0 ? 99 : a) - (b < 0 ? 99 : b) })
        for (const level of levels) {
            out.push({ kind: "section", title: levelTitle(level), level: level })
            for (const e of list)
                if (e.spell.level === level)
                    out.push(Object.assign({ kind: "spell" }, e))
        }
        return out
    }
    onRowsChanged: {
        selected = Math.max(0, Math.min(selected, rows.length - 1))
        if (rows.length > 0 && rows[selected].kind !== "spell") move(1)
    }
    // What the highlighted spell does, looked up once.
    onRowChanged: if (row.kind === "spell" && visible) backend.loadSpell(row.spell.name)

    function load() {
        Qt.callLater(function () {
            backend.loadSpellbook()
            if (page.row.kind === "spell") backend.loadSpell(page.row.spell.name)
        })
    }
    readonly property string characterId: c.id || ""
    onPdfChanged: if (visible) load()
    onCharacterIdChanged: if (visible) load()
    onVisibleChanged: {
        note = ""
        if (visible) load()
    }

    function move(delta) {
        let i = selected
        do { i += delta } while (i >= 0 && i < rows.length && rows[i].kind !== "spell")
        if (i < 0 || i >= rows.length)
            return
        selected = i
        list.positionViewAtIndex(i, ListView.Contain)
    }
    function focusSearch() { search.forceActiveFocus() }
    function leaveSearch() {
        if (!search.activeFocus)
            return
        search.text = ""
        query = ""
    }
    function add() { addDialog.start() }
    // Cards for the spells listed, as the search and V leave them.
    function printCards() {
        const out = []
        for (const r of rows) {
            if (r.kind !== "spell") continue
            const s = r.spell
            out.push({ name: plainName(s).replace(/\s*\([^)]*\)\s*$/, ""), level: s.level, time: timeText(s.time),
                       range: s.range || "", components: s.components || "", duration: s.duration || "", notes: notesText(s) })
        }
        if (out.length > 0) backend.makeSpellCards(out)
    }
    function toggleOnlyPrepared() { if (prepares) onlyPrepared = !onlyPrepared }
    function remove() { if (row.from === "own") backend.removeSpell(row.index) }
    // The highlighted spell's menu: the ⋯ button or a right-click.
    function rowActions() {
        if (row.kind !== "spell") return []
        const s = row.spell
        const out = [{ text: qsTr("Cast it") + win.fixedHint("Enter"), run: choose }]
        if (prepares && s.level > 0 && needsPreparing(s) && !alwaysPrepared(s))
            out.push({ text: (isPrepared(s) ? qsTr("Unprepare it") : qsTr("Prepare it")) + win.hint("prepare"), run: togglePrepared })
        if (row.from === "own")
            out.push({ text: qsTr("Remove it") + win.fixedHint("Del"), run: remove })
        return out
    }

    // P: prepared today, or not. Cantrips and the always-prepared stay.
    function togglePrepared() {
        const s = row.spell
        if (!prepares || !needsPreparing(row.spell || {}) || row.kind !== "spell" || s.level === 0 || alwaysPrepared(s))
            return
        const key = String(s.name).toLowerCase()
        const names = []
        for (const e of all) {
            const k = String(e.spell.name).toLowerCase()
            if (e.spell.level > 0 && !alwaysPrepared(e.spell) && chosen.indexOf(k) >= 0 && k !== key && names.indexOf(e.spell.name) < 0)
                names.push(e.spell.name)
        }
        if (chosen.indexOf(key) < 0)
            names.push(s.name)
        backend.setPrepared(names)
    }

    // Enter: cast the highlighted spell. With one way to cast it, it's cast
    // at once; with more (a higher slot, a ritual, the pact slot) the dialog
    // asks which.
    function choose() {
        const s = row.spell
        if (row.kind !== "spell")
            return
        if (s.level === 0) {
            note = qsTr("%1 is a cantrip: it needs no slot.").arg(plainName(s))
            return
        }
        const ways = []
        for (const slot of slots)
            if (slot.level >= s.level && slot.left > 0)
                ways.push({ slot: slot.level, left: slot.left })
        if (pact && pact.level >= s.level && pact.left > 0)
            ways.push({ slot: -1, level: pact.level, left: pact.left })
        if (ritual(s))
            ways.push({ slot: 0 })
        if (ways.length === 0) {
            note = qsTr("No slot of level %1 or higher is left. A long rest brings them back.").arg(s.level)
            return
        }
        if (ways.length === 1) {
            cast(s, ways[0])
            return
        }
        castDialog.ask(s, ways)
    }
    function cast(s, way) {
        if (backend.castSpell(s.level, way.slot, plainName(s)) !== "") {
            note = qsTr("There was no slot left for it.")
            return
        }
        note = way.slot === 0 ? qsTr("%1 cast as a ritual, without a slot.").arg(plainName(s))
             : way.slot < 0 ? qsTr("%1 cast with a pact slot.").arg(plainName(s))
             : qsTr("%1 cast with a level %2 slot.").arg(plainName(s)).arg(way.slot)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            Label {
                Layout.fillWidth: true
                text: qsTr("Spells")
                font.pixelSize: 20
                font.bold: true
                elide: Text.ElideRight
            }
            Button {
                objectName: "onlyPreparedButton"
                visible: page.prepares && page.all.length > 0
                text: page.onlyPrepared ? (qsTr("All spells") + win.hint("filter")) : (qsTr("Only prepared") + win.hint("filter"))
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: page.toggleOnlyPrepared()
            }
            Button {
                objectName: "spellCardsButton"
                visible: page.rows.some(function (r) { return r.kind === "spell" })
                enabled: backend.loading.indexOf("spellcards") < 0
                text: backend.loading.indexOf("spellcards") >= 0 ? qsTr("Making cards…") : (qsTr("Spell cards") + win.hint("print"))
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: page.printCards()
            }
            Button {
                objectName: "addSpellButton"
                text: qsTr("Add…")
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: page.add()
            }
            TextField {
                id: search
                objectName: "spellSearch"
                Layout.preferredWidth: Math.min(220, page.width / 3)
                visible: page.all.length > 0 || page.query !== ""
                placeholderText: (qsTr("Search") + win.hint("search"))
                Material.roundedScale: theme.radius
                onTextEdited: { page.query = text; page.selected = 0; list.positionViewAtBeginning() }
                onAccepted: listPane.forceActiveFocus()
            }
        }

        // Spell cards just made: where they are, and a way to them.
        RowLayout {
            objectName: "spellCardsReady"
            Layout.fillWidth: true
            visible: backend.notice.kind === "spellcards"
            spacing: 12
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: qsTr("%Ln cards, nine to a page, saved as %1. Cut along the lines; a long spell goes on over the next card.", "", backend.notice.count || 0)
                      .arg(backend.notice.path || "")
                color: win.subtle
            }
            Button {
                text: qsTr("Open it to print")
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: backend.openNoticeFile()
            }
            Button {
                text: qsTr("Close")
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: backend.dismissNotice()
            }
        }

        // How the character casts, and how many are prepared.
        Label {
            objectName: "castingLine"
            Layout.fillWidth: true
            visible: text !== ""
            text: {
                const parts = []
                for (const one of page.castings) {
                    const bits = []
                    if (one.dc) bits.push(qsTr("Spell save DC %1").arg(one.dc))
                    if (one.attack) bits.push(qsTr("Spell attack %1").arg(one.attack))
                    if (one.ability) bits.push(one.ability)
                    // With several, each line says whose it is.
                    parts.push((page.castings.length > 1 && one.class ? one.class + ": " : "") + bits.join(", "))
                }
                if (page.prepares && page.all.length > 0) parts.push(qsTr("%Ln prepared", "", page.preparedCount))
                return parts.join("   ·   ")
            }
            textFormat: Text.PlainText
            color: win.subtle
            wrapMode: Text.Wrap
        }

        // The slots: a dot for each, filled while it's there to use. A click
        // uses one, or gives a used one back.
        Flow {
            objectName: "slotRow"
            Layout.fillWidth: true
            visible: page.slots.length > 0 || page.pact !== null
            spacing: 18
            Repeater {
                model: page.slots.concat(page.pact ? [Object.assign({ pact: true }, page.pact)] : [])
                RowLayout {
                    id: slotGroup
                    required property var modelData
                    spacing: 6
                    Label {
                        text: slotGroup.modelData.pact ? qsTr("Pact, level %1").arg(slotGroup.modelData.level)
                                                       : qsTr("Level %1").arg(slotGroup.modelData.level)
                        font.pixelSize: 12
                        font.bold: true
                        color: win.subtle
                    }
                    Repeater {
                        model: slotGroup.modelData.max
                        Rectangle {
                            required property int index
                            readonly property bool there: index < slotGroup.modelData.left
                            objectName: "slot" + (slotGroup.modelData.pact ? "P" : slotGroup.modelData.level) + "_" + index
                            implicitWidth: 14
                            implicitHeight: 14
                            radius: 7
                            color: there ? theme.accent : "transparent"
                            border.color: there ? theme.accent : win.subtle
                            border.width: 1.5
                            TapHandler {
                                onTapped: backend.useSlot(slotGroup.modelData.pact ? -1 : slotGroup.modelData.level, parent.there ? 1 : -1)
                            }
                        }
                    }
                }
            }
        }

        ListView {
            id: list
            objectName: "spellList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: page.rows
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { }

            delegate: Loader {
                id: entry
                required property var modelData
                required property int index
                width: ListView.view.width - 12
                sourceComponent: modelData.kind === "section" ? sectionTitle : spellCard

                Component {
                    id: sectionTitle
                    Label {
                        topPadding: entry.index === 0 ? 0 : 14
                        bottomPadding: 2
                        leftPadding: 12
                        text: entry.modelData.title
                        textFormat: Text.PlainText
                        font.pixelSize: 12
                        font.bold: true
                        color: win.subtle
                    }
                }

                Component {
                    id: spellCard
                    Rectangle {
                        id: card
                        readonly property var s: entry.modelData.spell
                        readonly property bool open: entry.index === page.selected
                        readonly property var info: open ? page.textOf(s) : null
                        readonly property bool ready: page.isPrepared(s)
                        implicitHeight: body.implicitHeight + 16
                        radius: Math.min(4, theme.radius)
                        color: open ? theme.colors.selection : "transparent"
                        TapHandler { onTapped: page.selected = entry.index }
                        TapHandler { acceptedButtons: Qt.RightButton; onTapped: spellMenu.open(true) }
                        RowMenu {
                            id: spellMenu
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 4
                            onOpening: page.selected = entry.index
                            actions: page.rowActions
                        }

                        ColumnLayout {
                            id: body
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 8
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12 + spellMenu.width
                            spacing: 3

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                // Prepared today, or not; only for a class
                                // that prepares.
                                Rectangle {
                                    visible: page.prepares && card.s.level > 0 && page.needsPreparing(card.s)
                                    implicitWidth: 10
                                    implicitHeight: 10
                                    radius: 5
                                    color: card.ready ? theme.accent : "transparent"
                                    border.color: card.ready ? theme.accent : win.subtle
                                    border.width: 1.5
                                    TapHandler {
                                        onTapped: { page.selected = entry.index; page.togglePrepared() }
                                    }
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: page.plainName(card.s)
                                    textFormat: Text.PlainText
                                    font.bold: true
                                    opacity: card.ready ? 1 : 0.6
                                    elide: Text.ElideRight
                                }
                                Label {
                                    visible: page.ritual(card.s)
                                    text: qsTr("Ritual")
                                    font.pixelSize: 12
                                    color: theme.accent
                                }
                                Label {
                                    text: page.alwaysPrepared(card.s) ? qsTr("Always prepared")
                                        : entry.modelData.from === "own" ? qsTr("Added here")
                                        : card.s.class || card.s.school || ""
                                    textFormat: Text.PlainText
                                    color: win.subtle
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                    Layout.maximumWidth: card.width / 3
                                }
                            }
                            // Casting time, range, duration and the save or attack.
                            Label {
                                Layout.fillWidth: true
                                visible: text !== ""
                                text: {
                                    const i = card.info || {}
                                    const time = i.time || page.timeText(card.s.time)
                                    return [time, i.range || card.s.range, i.duration || card.s.duration,
                                            card.s.saveHit, i.components || card.s.components]
                                        .filter(function (t) { return t }).join("   ·   ")
                                }
                                textFormat: Text.PlainText
                                color: theme.accent
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: text !== ""
                                text: page.notesText(card.s)
                                textFormat: Text.PlainText
                                color: win.subtle
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                            }
                            // What it does, once looked up.
                            Label {
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                visible: card.open
                                text: card.info === null ? qsTr("Looking it up on the wiki…")
                                    : card.info.missing ? qsTr("The wikis have no page for this spell.")
                                    : card.info.text || ""
                                textFormat: Text.PlainText
                                color: card.info === null || card.info.missing ? win.subtle : theme.foreground
                                wrapMode: Text.Wrap
                                lineHeight: 1.15
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: card.open && card.info !== null && (card.info.kind || "") !== ""
                                text: (card.info || {}).kind || ""
                                textFormat: Text.PlainText
                                color: win.subtle
                                font.pixelSize: 12
                                font.italic: true
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }
            }
        }

        Label {
            objectName: "spellsEmpty"
            Layout.fillWidth: true
            Layout.fillHeight: page.rows.length === 0
            visible: page.rows.length === 0
            verticalAlignment: Text.AlignTop
            wrapMode: Text.Wrap
            color: win.subtle
            text: page.pdf !== "" && (page.reading || !page.current) ? qsTr("Reading the spells from the sheet…")
                : page.query !== "" ? qsTr("No spell mentions “%1”.").arg(page.query)
                : page.onlyPrepared ? (win.mouseMode ? qsTr("No spells are prepared. The circle by a spell prepares it; All spells shows them all.") : qsTr("No spells are prepared. %1 prepares the highlighted one; %2 shows them all.").arg(win.k("prepare")).arg(win.k("filter")))
                : (win.mouseMode ? qsTr("No spells yet. They're read from the character's sheet, such as a D&D Beyond export; Add… adds one.") : qsTr("No spells yet. They're read from the character's sheet, such as a D&D Beyond export; add one with %1.").arg(win.k("add")))
        }
        Label {
            objectName: "spellNote"
            Layout.fillWidth: true
            visible: text !== ""
            text: page.note !== "" ? page.note
                : page.row.kind !== "spell" ? ""
                : page.row.from === "own" ? (win.mouseMode ? "" : qsTr("Enter casts it · %1 prepares it · Delete removes it").arg(win.k("prepare")))
                : page.prepares ? (win.mouseMode ? "" : qsTr("Enter casts it · %1 prepares it").arg(win.k("prepare"))) : (win.mouseMode ? "" : qsTr("Enter casts it"))
            horizontalAlignment: Text.AlignRight
            elide: Text.ElideRight
            color: page.note !== "" ? theme.accent : win.subtle
            font.pixelSize: 12
        }
    }

    // Which slot to cast with.
    Dialog {
        id: castDialog
        objectName: "castDialog"
        property var spell: ({})
        property var ways: []
        property int choice: 0
        anchors.centerIn: Overlay.overlay
        width: Math.min(380, win.width - 40)
        modal: true
        focus: true
        title: qsTr("Cast %1").arg(page.plainName(spell))
        standardButtons: Dialog.Cancel
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        function ask(s, list) {
            spell = s
            ways = list
            choice = 0
            open()
        }
        function pick(i) {
            if (i < 0 || i >= ways.length)
                return
            const way = ways[i]
            close()
            page.cast(spell, way)
        }
        onClosed: listPane.forceActiveFocus()

        contentItem: ColumnLayout {
            spacing: 4
            focus: true
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Keys.onUpPressed: castDialog.choice = Math.max(0, castDialog.choice - 1)
            Keys.onDownPressed: castDialog.choice = Math.min(castDialog.ways.length - 1, castDialog.choice + 1)
            Keys.onReturnPressed: castDialog.pick(castDialog.choice)
            Keys.onEnterPressed: castDialog.pick(castDialog.choice)
            Keys.onPressed: function (event) {
                const n = event.key - Qt.Key_1
                if (n >= 0 && n < 9 && n < castDialog.ways.length) {
                    castDialog.pick(n)
                    event.accepted = true
                }
            }
            Repeater {
                model: castDialog.ways
                Rectangle {
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    implicitHeight: wayLabel.implicitHeight + 16
                    radius: Math.min(4, theme.radius)
                    color: index === castDialog.choice ? theme.colors.selection : "transparent"
                    TapHandler { onTapped: castDialog.pick(index) }
                    Label {
                        id: wayLabel
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        text: (index + 1) + "   " + (modelData.slot === 0 ? qsTr("As a ritual: no slot, 10 minutes longer")
                              : modelData.slot < 0 ? qsTr("Pact slot, level %1 (%2 left)").arg(modelData.level).arg(modelData.left)
                              : qsTr("Level %1 slot (%2 left)").arg(modelData.slot).arg(modelData.left))
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
    }

    // A spell to add: from the class's list on the wiki, or by name.
    Dialog {
        id: addDialog
        objectName: "addSpellDialog"
        property int choice: 0
        property string problem: ""
        readonly property var matches: {
            const q = addName.text.trim().toLowerCase()
            if (q === "")
                return backend.classSpells.slice(0, 60)
            return backend.classSpells.filter(function (s) { return String(s.name).toLowerCase().indexOf(q) >= 0 }).slice(0, 60)
        }
        anchors.centerIn: Overlay.overlay
        width: Math.min(520, win.width - 40)
        height: Math.min(520, win.height - 40)
        modal: true
        focus: true
        title: qsTr("Add a spell")
        standardButtons: Dialog.Ok | Dialog.Cancel
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        function start() {
            addName.text = ""
            addLevel.value = 1
            choice = 0
            problem = ""
            open()
        }
        onOpened: addName.forceActiveFocus()
        onClosed: listPane.forceActiveFocus()
        onAccepted: {
            const picked = matches.length > 0 ? matches[Math.min(choice, matches.length - 1)]
                         : { name: addName.text, level: addLevel.value }
            problem = backend.addSpell(picked)
            if (problem !== "") {
                open()
                return
            }
            page.note = qsTr("%1 added.").arg(picked.name)
        }
        Component.onCompleted: standardButton(Dialog.Ok).text = qsTr("Add")

        ColumnLayout {
            anchors.fill: parent
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            TextField {
                id: addName
                objectName: "addSpellName"
                Layout.fillWidth: true
                placeholderText: backend.classSpells.length > 0 ? (page.severalClasses ? qsTr("Search the classes' spells, or type a name") : qsTr("Search the class's spells, or type a name"))
                                                                : qsTr("The spell's name")
                maximumLength: 80
                Material.roundedScale: theme.radius
                onTextEdited: { addDialog.choice = 0; addDialog.problem = "" }
                Keys.onUpPressed: addDialog.choice = Math.max(0, addDialog.choice - 1)
                Keys.onDownPressed: addDialog.choice = Math.min(addDialog.matches.length - 1, addDialog.choice + 1)
                onAccepted: addDialog.accept()
            }
            ListView {
                id: addList
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: addDialog.matches.length > 0
                clip: true
                model: addDialog.matches
                currentIndex: addDialog.choice
                onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
                ScrollBar.vertical: ScrollBar { }
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width: ListView.view.width - 12
                    implicitHeight: addRow.implicitHeight + 12
                    radius: Math.min(4, theme.radius)
                    color: index === addDialog.choice ? theme.colors.selection : "transparent"
                    TapHandler { onTapped: addDialog.choice = index }
                    RowLayout {
                        id: addRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        Label {
                            Layout.fillWidth: true
                            text: modelData.name
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                        Label {
                            text: page.levelTitle(modelData.level) + (modelData.school ? "  ·  " + modelData.school : "")
                                  + (page.severalClasses && modelData.classes ? "  ·  " + modelData.classes.join(", ") : "")
                            textFormat: Text.PlainText
                            color: win.subtle
                            font.pixelSize: 12
                        }
                    }
                }
            }
            // Not on the list (or no list, offline): by name, at a level.
            RowLayout {
                Layout.fillWidth: true
                visible: addDialog.matches.length === 0
                spacing: 10
                Label {
                    Layout.fillWidth: true
                    text: addName.text.trim() === "" ? qsTr("Type the spell's name.")
                                                     : qsTr("Not on the class's list; it's added by name, at this level:")
                    color: win.subtle
                    wrapMode: Text.Wrap
                }
                SpinBox {
                    id: addLevel
                    objectName: "addSpellLevel"
                    from: 0
                    to: 9
                    value: 1
                    Material.roundedScale: theme.radius
                    textFromValue: function (v) { return v === 0 ? qsTr("Cantrip") : qsTr("Level %1").arg(v) }
                    valueFromText: function (t) { const n = parseInt(t.replace(/\D/g, "")); return isNaN(n) ? 0 : n }
                }
            }
            Item { Layout.fillHeight: addDialog.matches.length === 0 }
            Label {
                Layout.fillWidth: true
                visible: addDialog.problem !== ""
                wrapMode: Text.Wrap
                color: theme.colors.red
                text: addDialog.problem === "exists" ? qsTr("That spell has been added already.")
                    : addDialog.problem === "name" ? qsTr("Type the spell's name.")
                    : addDialog.problem === "full" ? qsTr("That's as many as a character can have.")
                    : qsTr("It couldn't be saved.")
            }
        }
    }
}
