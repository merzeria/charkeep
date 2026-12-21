import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// What a character carries: weapons with their attacks, armor and shield
// with the Armor Class they make, gear, magic items and attunement, and
// coins. Every change is saved to the character list at once; W writes it
// all to the sheet.
Item {
    id: page

    // "gear" for what's carried, "extras" for bonuses, feats, proficiencies
    // and traits added by hand.
    property string section: "gear"
    onSectionChanged: { selected = 0; editing = "" }
    readonly property var equipment: backend.character.equipment || ({})
    readonly property var extras: backend.character.extras || ({})
    readonly property var derived: backend.derived
    readonly property bool hasSheet: (backend.character.pdf || "") !== ""
    readonly property var rows: section === "extras" ? extraRows : gearRows
    readonly property var extraRows: {
        const out = []
        const bonuses = extras.bonuses || ({})
        const bonus = function (key, name, value, detail) {
            out.push({ kind: "bonus", key: key, index: 0, name: name, value: value, detail: detail || "" })
        }
        const ownNumbers = !hasSheet || (backend.character.build && backend.character.build.skills)
        const hp = backend.character.hp || ({})
        if (ownNumbers && hp.max > 0)
            bonus("hp", qsTr("Hit point maximum"), String(hp.max), qsTr("Change it for a homebrew trait or a feat Character Keeper doesn't know"))
        bonus("ac", qsTr("Armor Class"), win.signed(equipment.acBonus || 0), qsTr("On top of armor, shield and items"))
        bonus("initiative", qsTr("Initiative"), win.signed(bonuses.initiative || 0))
        if (ownNumbers) {
            bonus("speed", qsTr("Speed"), qsTr("%1 ft.").arg(win.signed(bonuses.speed || 0)), qsTr("In steps of 5 feet"))
            bonus("saves", qsTr("Saving throws"), win.signed(bonuses.saves || 0), qsTr("All six"))
            bonus("passive", qsTr("Passive Perception"), win.signed(bonuses.passive || 0))
        }
        bonus("attack", qsTr("Attack rolls"), win.signed(bonuses.attack || 0), qsTr("Every weapon and unarmed strike"))
        bonus("damage", qsTr("Damage rolls"), win.signed(bonuses.damage || 0), qsTr("Every weapon and unarmed strike"))
        if (derived.spellcasting) {
            bonus("spellDc", qsTr("Spell save DC"), win.signed(bonuses.spellDc || 0), qsTr("Now %1").arg(derived.spellcasting.dc))
            bonus("spellAttack", qsTr("Spell attack"), win.signed(bonuses.spellAttack || 0), qsTr("Now %1").arg(win.signed(derived.spellcasting.attack)))
        }
        const feats = (backend.character.feats || []).concat(((backend.character.build || {}).feats) || [])
        for (let i = 0; i < feats.length; i++) {
            const name = typeof feats[i] === "object" ? feats[i].name : String(feats[i])
            out.push({ kind: "feat", index: i, name: name, value: "", detail: page.featDetail(name) })
        }
        const profs = extras.profs || []
        for (let j = 0; j < profs.length; j++)
            out.push({ kind: "prof", index: j, name: page.profName(profs[j]), value: "", detail: page.profKind(profs[j].type) })
        const traits = extras.traits || []
        for (let k = 0; k < traits.length; k++)
            out.push({ kind: "trait", index: k, name: typeof traits[k] === "object" ? traits[k].name : String(traits[k]),
                       value: "", detail: typeof traits[k] === "object" ? (traits[k].text || "").split("\n")[0] : "" })
        return out
    }
    readonly property var gearRows: {
        const out = []
        const attacks = derived.attacks || []
        const weapons = equipment.weapons || []
        for (let i = 0; i < weapons.length; i++) {
            const a = attacks.find(function (x) { return x.index === i }) || ({})
            // A gun with Reload: what's left in it, as the bar plugin counts.
            const left = a.shots ? page.shotsLeft(a) : -1
            out.push({ kind: "weapon", index: i, value: a.bonus || "",
                       name: (a.name || weapons[i].name) + ((weapons[i].qty || 1) > 1 ? " ×" + weapons[i].qty : ""),
                       detail: [a.damage || qsTr("Not a weapon in these rules"),
                                left >= 0 ? qsTr("%1 of %2 shots loaded").arg(left).arg(a.shots) : "",
                                a.notes || ""].filter(function (s) { return s !== "" }).join(" · "),
                       proficient: a.proficient !== false, mastery: a.mastery || "", masteryText: a.masteryText || "" })
        }
        // Weapons the character has mastered (2024 rules) without carrying
        // them: they have attacks all the same, and can be carried here.
        const masteredOnly = derived.masteredNotCarried || []
        for (let m = 0; m < masteredOnly.length; m++) {
            const a = masteredOnly[m]
            out.push({ kind: "mastered", index: m, value: "", name: a.name, known: a.known,
                       detail: a.known ? qsTr("No attack until it's carried") : qsTr("Not a weapon Character Keeper knows; add it by hand"),
                       proficient: true, mastery: a.mastery || "", masteryText: a.masteryText || "" })
        }
        // Counting ammunition is a table's choice; reloading is counted
        // either way. When it's on, the bar plugin spends what's here. Only
        // shown when something carried fires ammunition.
        const kinds = []
        for (const a of attacks)
            if (a.ammo && kinds.indexOf(a.ammo) < 0)
                kinds.push(a.ammo)
        const counting = equipment.countAmmo === true
        if (kinds.length > 0)
            out.push({ kind: "ammoSwitch", index: 0, name: qsTr("Count ammunition"), value: counting ? qsTr("On") : qsTr("Off"),
                       detail: counting ? qsTr("Shots and reloads in the bar plugin use up what's carried.")
                                        : qsTr("Off, as many tables play. Reloading is counted either way.") })
        if (counting) {
            const stock = ((extras.table || {}).ammo) || ({})
            for (const k of kinds)
                out.push({ kind: "ammo", coin: k, index: 0, name: page.ammoName(k), value: Math.max(0, stock[k] || 0),
                           detail: qsTr("Ammunition") })
        }
        if (equipment.armor)
            out.push({ kind: "armor", index: 0, name: equipment.armor.name + (equipment.armor.magic ? " +" + equipment.armor.magic : ""),
                       value: armorBase(equipment.armor), detail: qsTr("Worn") })
        if (equipment.shield)
            out.push({ kind: "shield", index: 0, name: qsTr("Shield") + (equipment.shield.magic ? " +" + equipment.shield.magic : ""),
                       value: win.signed(2 + (equipment.shield.magic || 0)), detail: qsTr("Armor Class") })
        const items = equipment.items || []
        for (let j = 0; j < items.length; j++)
            out.push({ kind: "item", index: j, name: items[j].name, value: "×" + items[j].qty,
                       detail: items[j].weight ? qsTr("%1 lb. each").arg(Number(items[j].weight).toLocaleString(Qt.locale(translator.language), "f", items[j].weight % 1 ? 1 : 0)) : "" })
        const magic = equipment.magic || []
        for (let k = 0; k < magic.length; k++) {
            const known = (backend.catalog.magicItems || []).find(function (m) { return m.name === magic[k].name })
            const needs = known ? known.attunement : magic[k].attunement === true
            const effect = known ? (known.effect || {}) : (magic[k].effect || {})
            out.push({ kind: "magic", index: k, name: magic[k].name, attuned: magic[k].attuned === true,
                       needsAttunement: needs, value: "",
                       detail: [magic[k].attuned ? qsTr("Attuned") : needs ? qsTr("Needs attunement") : "",
                                page.effectText(effect),
                                magic[k].url ? qsTr("D&D 5e Wiki") : ""].filter(function (t) { return t !== "" }).join(" · ") })
        }
        const coins = derived.coins || ({})
        const names = { pp: qsTr("Platinum"), gp: qsTr("Gold"), ep: qsTr("Electrum"), sp: qsTr("Silver"), cp: qsTr("Copper") }
        for (const coin of ["pp", "gp", "ep", "sp", "cp"])
            out.push({ kind: "coin", coin: coin, index: 0, name: names[coin], value: coins[coin] || 0, detail: coin.toUpperCase() })
        return out
    }
    property int selected: 0
    // The coin whose field has the keyboard, after Enter on its row.
    property string editing: ""
    readonly property bool picking: picker.opened
    readonly property var row: rows[Math.min(selected, rows.length - 1)] || ({})

    function shotsLeft(a) {
        const n = (((extras.table || {}).shots) || {})[a.name]
        return typeof n === "number" && n >= 0 ? Math.min(a.shots, Math.floor(n)) : a.shots
    }
    function ammoName(kind) {
        return ({ bullets: qsTr("Bullets"), arrows: qsTr("Arrows"), bolts: qsTr("Bolts"), slingBullets: qsTr("Sling bullets"),
                  needles: qsTr("Needles"), cells: qsTr("Energy cells") })[kind] || kind
    }
    function armorBase(worn) {
        const known = (backend.catalog.armor || []).find(function (a) { return a.name === worn.name })
        return known ? qsTr("AC %1").arg(known.base + (worn.magic || 0)) : ""
    }
    function sectionTitle(kind) {
        return ({ weapon: qsTr("Weapons"), armor: qsTr("Armor"), shield: qsTr("Armor"), item: qsTr("Gear"),
                  magic: qsTr("Magic items"), coin: qsTr("Coins"), ammoSwitch: qsTr("Ammunition"), ammo: qsTr("Ammunition"), bonus: qsTr("Bonuses"), feat: qsTr("Feats"),
                  prof: qsTr("Proficiencies"), trait: qsTr("Traits"), mastered: qsTr("Mastered, not carried") })[kind] || ""
    }
    function effectText(e) {
        const parts = []
        if (e.ac) parts.push(qsTr("%1 AC").arg(win.signed(e.ac)))
        if (e.saves) parts.push(qsTr("%1 saves").arg(win.signed(e.saves)))
        if (e.spellAttack) parts.push(qsTr("%1 spell attack").arg(win.signed(e.spellAttack)))
        if (e.spellDc) parts.push(qsTr("%1 spell save DC").arg(win.signed(e.spellDc)))
        if (e.unarmoredAc) parts.push(qsTr("%1 AC without armor").arg(win.signed(e.unarmoredAc)))
        for (const a in (e.score || {})) parts.push(qsTr("%1 %2").arg(win.abilityName(a)).arg(e.score[a]))
        return parts.join(", ")
    }
    function featData(name) {
        const lower = String(name).toLowerCase()
        const rules = backend.character.rules === "2024" ? "2024" : "2014"
        let found = null
        for (const f of backend.catalog.feats || [])
            if ((!f.rules || f.rules === rules) && lower.startsWith(f.name.toLowerCase())) found = f
        return found
    }
    function featDetail(name) {
        const f = featData(name)
        if (!f) return qsTr("Recorded; add what it does as bonuses or proficiencies")
        const parts = []
        if (f.hpPerLevel) parts.push(qsTr("+%1 hit points a level").arg(f.hpPerLevel))
        if (f.speed) parts.push(qsTr("+%1 ft. speed").arg(f.speed))
        if (f.passive) parts.push(qsTr("+%1 passive Perception").arg(f.passive))
        if (f.initiative) parts.push(qsTr("Adds to initiative"))
        if (f.dexMax) parts.push(qsTr("Up to +%1 Dexterity in medium armor").arg(f.dexMax))
        if (f.armor) parts.push(qsTr("Armor training"))
        if (f.weapons) parts.push(qsTr("Weapon proficiency"))
        if (f.saveChoice)
            parts.push(String(name).indexOf("(") > 0 ? qsTr("Saving throw proficiency")
                                                     : qsTr("A saving throw, named in brackets: Resilient (Wisdom)"))
        return parts.length ? parts.join(" · ") : qsTr("Nothing to count; it's on the sheet")
    }
    function profKind(type) {
        return ({ skill: qsTr("Skill"), expertise: qsTr("Expertise"), save: qsTr("Saving throw"), armor: qsTr("Armor training"),
                  weapon: qsTr("Weapon"), tool: qsTr("Tool"), language: qsTr("Language") })[type] || type
    }
    function profName(p) {
        if (p.type === "skill" || p.type === "expertise") return win.skillName(p.name)
        if (p.type === "save") return win.abilityName(p.name)
        if (p.type === "armor") return page.armorName(p.name)
        return p.name
    }
    function armorName(key) {
        return ({ light: qsTr("Light armor"), medium: qsTr("Medium armor"), heavy: qsTr("Heavy armor"), shields: qsTr("Shields") })[key] || key
    }
    function move(delta) {
        selected = Math.max(0, Math.min(rows.length - 1, selected + delta))
        list.positionViewAtIndex(selected, ListView.Contain)
    }
    function adjust(delta) {
        const r = row
        if (r.kind === "weapon" || r.kind === "armor" || r.kind === "shield") backend.changeEquipment(r.kind, r.index, "magic", delta)
        else if (r.kind === "item") backend.changeEquipment("item", r.index, "qty", delta)
        else if (r.kind === "coin") backend.setCoin(r.coin, r.value + delta)
        else if (r.kind === "ammo") backend.setAmmo(r.coin, r.value + delta)
        else if (r.kind === "ammoSwitch") backend.setCountAmmo(delta > 0)
        else if (r.kind === "bonus") backend.changeBonus(r.key, delta > 0 ? Math.min(delta, 5) : Math.max(delta, -5))
    }
    function choose() {
        if (row.kind === "coin" || row.kind === "ammo") {
            editing = ""
            editing = row.coin
        } else if (row.kind === "ammoSwitch") backend.setCountAmmo(equipment.countAmmo !== true)
        else if (row.kind === "magic") backend.changeEquipment("magic", row.index, "attune")
        else if (row.kind === "weapon") backend.changeEquipment("weapon", row.index, "proficient")
    }
    function remove() {
        if (row.kind === "bonus") {
            // Back to no bonus at all.
            const v = row.key === "ac" ? (equipment.acBonus || 0) : ((extras.bonuses || {})[row.key] || 0)
            if (row.key !== "hp" && v !== 0) backend.changeBonus(row.key, row.key === "speed" ? -v / 5 : -v)
        } else if (row.kind === "feat" || row.kind === "prof" || row.kind === "trait") {
            backend.removeExtra(row.kind, row.index)
            selected = Math.min(selected, rows.length - 1)
        } else if (row.kind && ["coin", "mastered", "ammo", "ammoSwitch"].indexOf(row.kind) < 0) {
            backend.changeEquipment(row.kind, row.index, "remove")
            selected = Math.min(selected, rows.length - 1)
        }
    }
    function attune() { if (row.kind === "magic") backend.changeEquipment("magic", row.index, "attune") }
    function toggleProficient() { if (row.kind === "weapon") backend.changeEquipment("weapon", row.index, "proficient") }
    function add() { picker.open() }
    // The highlighted row's menu: the ⋯ button or a right-click.
    function rowActions() {
        const r = row, out = []
        const step = function (text, by) { return { text: text, run: function () { page.adjust(by) } } }
        const del = { text: qsTr("Remove it") + win.fixedHint("Del"), run: remove }
        if (r.kind === "weapon" || r.kind === "armor" || r.kind === "shield") {
            out.push(step(qsTr("Magic bonus +1"), 1), step(qsTr("Magic bonus −1"), -1))
            if (r.kind === "weapon") out.push({ text: qsTr("Proficient, or not") + win.hint("proficient"), run: toggleProficient })
            if (r.kind === "weapon" && backend.character.rules === "2024")
                out.push({ text: qsTr("Mastered, or not"), run: function () { backend.changeEquipment("weapon", r.index, "mastery") } })
            out.push(del)
        } else if (r.kind === "item") {
            out.push(step(qsTr("One more"), 1), step(qsTr("One fewer"), -1), del)
        } else if (r.kind === "magic") {
            out.push({ text: qsTr("Attune, or end it") + win.hint("attune"), run: attune }, del)
        } else if (r.kind === "coin" || r.kind === "ammo") {
            out.push({ text: qsTr("Type the amount") + win.fixedHint("Enter"), run: choose },
                     step(qsTr("+1"), 1), step(qsTr("−1"), -1), step(qsTr("+10"), 10), step(qsTr("−10"), -10))
        } else if (r.kind === "ammoSwitch") {
            out.push({ text: equipment.countAmmo === true ? qsTr("Stop counting ammunition") : qsTr("Count ammunition"), run: choose })
        } else if (r.kind === "bonus") {
            out.push(step(qsTr("Raise it"), 1), step(qsTr("Lower it"), -1))
            if (r.key !== "hp") out.push({ text: qsTr("Clear it") + win.fixedHint("Del"), run: remove })
        } else if (r.kind === "feat" || r.kind === "prof" || r.kind === "trait") {
            out.push(del)
        } else if (r.kind === "mastered" && r.known) {
            out.push({ text: qsTr("Carry it"), run: function () { backend.addEquipment({ kind: "weapon", name: r.name }) } })
        }
        return out
    }

    // Side by side when there's room; in a narrow window the summary goes
    // on top, scrolling on its own, and the list below.
    readonly property bool stacked: width < 680

    GridLayout {
        anchors.fill: parent
        columns: page.stacked ? 1 : 2
        rowSpacing: 16
        columnSpacing: 20

        // Everything carried, by kind.
        ColumnLayout {
            Layout.row: page.stacked ? 1 : 0
            Layout.column: 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 240
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: page.section === "extras" ? qsTr("Bonuses and traits") : qsTr("Equipment")
                    font.pixelSize: 20
                    font.bold: true
                    elide: Text.ElideRight
                }
                Button {
                    objectName: "addButton"
                    text: qsTr("Add…")
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: picker.open()
                }
            }

            ListView {
                id: list
                objectName: "equipmentList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2
                model: page.rows
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { }

                delegate: ColumnLayout {
                    id: entry
                    required property var modelData
                    required property int index
                    readonly property bool first: index === 0 || page.sectionTitle(page.rows[index - 1].kind) !== page.sectionTitle(modelData.kind)
                    readonly property bool editing: page.editing !== "" && page.editing === (modelData.coin || "")
                    onEditingChanged: if (editing) { coinField.forceActiveFocus(); coinField.selectAll() }
                    width: ListView.view.width
                    spacing: 2

                    Label {
                        visible: entry.first
                        Layout.topMargin: entry.index === 0 ? 0 : 12
                        Layout.leftMargin: 12
                        text: page.sectionTitle(entry.modelData.kind)
                        font.pixelSize: 12
                        font.bold: true
                        color: win.subtle
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: rowLayout.implicitHeight + 16
                        radius: Math.min(4, theme.radius)
                        color: entry.index === page.selected ? theme.colors.selection : "transparent"
                        RowMenu {
                            id: itemMenu
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.rightMargin: 4
                            onOpening: page.selected = entry.index
                            actions: page.rowActions
                        }

                        RowLayout {
                            id: rowLayout
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12 + itemMenu.width
                            spacing: 12

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1
                                Label {
                                    Layout.fillWidth: true
                                    text: entry.modelData.name
                                    textFormat: Text.PlainText
                                    font.bold: entry.modelData.kind !== "coin"
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    visible: text !== ""
                                    text: entry.modelData.detail || ""
                                    textFormat: Text.PlainText
                                    color: win.subtle
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }
                            }
                            // The weapon's mastery; hovering shows what it does.
                            Label {
                                id: masteryTag
                                visible: !!entry.modelData.mastery
                                text: entry.modelData.mastery || ""
                                textFormat: Text.PlainText
                                color: theme.accent
                                font.pixelSize: 12
                                font.bold: true
                                HoverHandler { id: masteryHover }
                                ToolTip.visible: masteryHover.hovered && entry.modelData.masteryText !== ""
                                ToolTip.text: entry.modelData.masteryText || ""
                                ToolTip.delay: 300
                            }
                            Label {
                                visible: (entry.modelData.kind === "weapon" || entry.modelData.kind === "mastered") && !entry.modelData.proficient
                                text: qsTr("Not proficient")
                                color: theme.colors.yellow
                                font.pixelSize: 12
                            }
                            Pill {
                                visible: entry.modelData.kind === "magic" && (entry.modelData.needsAttunement || entry.modelData.attuned)
                                text: qsTr("Attuned")
                                on: entry.modelData.attuned === true
                                onClicked: backend.changeEquipment("magic", entry.modelData.index, "attune")
                            }
                            Label {
                                visible: entry.modelData.kind !== "coin" && entry.modelData.kind !== "ammo"
                                text: entry.modelData.value
                                textFormat: Text.PlainText
                                font.pixelSize: 16
                                font.bold: true
                            }
                            TextField {
                                id: coinField
                                objectName: "coin-" + (entry.modelData.coin || "")
                                visible: entry.modelData.kind === "coin" || entry.modelData.kind === "ammo"
                                Layout.preferredWidth: 110
                                horizontalAlignment: Text.AlignRight
                                text: String(entry.modelData.value)
                                validator: IntValidator { bottom: 0; top: entry.modelData.kind === "ammo" ? 9999 : 10000000 }
                                Material.roundedScale: theme.radius
                                onEditingFinished: {
                                    page.editing = ""
                                    if (entry.modelData.kind === "ammo")
                                        backend.setAmmo(entry.modelData.coin, parseInt(text) || 0)
                                    else
                                        backend.setCoin(entry.modelData.coin, parseInt(text) || 0)
                                }
                                onAccepted: listPane.forceActiveFocus()
                            }
                        }
                        TapHandler { onTapped: page.selected = entry.index }
                        TapHandler { acceptedButtons: Qt.RightButton; onTapped: itemMenu.open(true) }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                visible: page.section === "extras" ? page.rows.filter(function (r) { return r.kind !== "bonus" }).length === 0
                                                   : page.rows.length <= 5
                text: page.section === "extras"
                      ? (win.mouseMode ? qsTr("A row's ⋯ button changes or removes it. Add brings a feat, a proficiency, a language or a trait, such as one of a species Character Keeper doesn't know.") : qsTr("←→ change the highlighted bonus. Press %1 to add a feat, a proficiency, a language or a trait, such as one of a species Character Keeper doesn't know.").arg(win.k("add")))
                      : (win.mouseMode ? qsTr("Nothing carried yet. Add brings weapons, armor, gear or magic items.") : qsTr("Nothing carried yet. Press %1 to add weapons, armor, gear or magic items.").arg(win.k("add")))
                color: win.subtle
                wrapMode: Text.Wrap
            }
        }

        // What it adds up to.
        Rectangle {
            objectName: "equipmentSummary"
            Layout.row: 0
            Layout.column: page.stacked ? 0 : 1
            Layout.preferredWidth: page.stacked ? -1 : 290
            Layout.fillWidth: page.stacked
            Layout.fillHeight: !page.stacked
            Layout.preferredHeight: page.stacked ? Math.min(summary.implicitHeight + 36, page.height * 0.4) : -1
            radius: theme.radius
            color: win.surface

            Flickable {
                anchors.fill: parent
                anchors.margins: 18
                contentHeight: summary.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds

                ColumnLayout {
                    id: summary
                    width: parent.width
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 18
                        ColumnLayout {
                            spacing: 0
                            Label {
                                objectName: "armorClass"
                                text: String(page.derived.ac || 10)
                                font.pixelSize: 40
                                font.bold: true
                                color: theme.accent
                            }
                            Label { text: qsTr("Armor Class"); color: win.subtle; font.pixelSize: 12 }
                        }
                        ColumnLayout {
                            spacing: 0
                            Label { text: win.signed(page.derived.initiative || 0); font.pixelSize: 22; font.bold: true }
                            Label { text: qsTr("Initiative"); color: win.subtle; font.pixelSize: 12 }
                        }
                        // A sheet's speed can be long ("30 ft. (Walking)"):
                        // it takes what room is left, and wraps.
                        ColumnLayout {
                            spacing: 0
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: page.derived.speed || "—"
                                font.pixelSize: 15
                                font.bold: true
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                            }
                            Label { text: qsTr("Speed"); color: win.subtle; font.pixelSize: 12 }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: win.subtle
                        font.pixelSize: 12
                        text: (page.derived.acParts || []).map(function (p) {
                            const v = win.signed(p.value)
                            switch (p.part) {
                            case "armor": return qsTr("%1 %2").arg(p.name).arg(p.value)
                            case "base": return qsTr("10 unarmored")
                            case "dex": return qsTr("%1 Dexterity").arg(v)
                            case "unarmored": return qsTr("%1 Unarmored Defense").arg(v)
                            case "shield": return qsTr("%1 shield").arg(v)
                            case "items": return qsTr("%1 magic items").arg(v)
                            case "style": return qsTr("%1 Defense style").arg(v)
                            default: return qsTr("%1 other").arg(v)
                            }
                        }).join("  ·  ")
                    }

                    // On the bonuses page: what they add up to in saves and passives.
                    Label { visible: page.section === "extras"; Layout.topMargin: 6; text: qsTr("Saving throws"); font.bold: true }
                    GridLayout {
                        visible: page.section === "extras"
                        columns: 3
                        columnSpacing: 18
                        rowSpacing: 4
                        Repeater {
                            model: ["str", "dex", "con", "int", "wis", "cha"]
                            delegate: RowLayout {
                                required property string modelData
                                readonly property var save: (page.derived.saves || {})[modelData] || ({})
                                spacing: 6
                                Label { text: win.abilityShort(modelData); color: win.subtle; font.pixelSize: 12 }
                                Label {
                                    text: win.signed(save.value || 0)
                                    font.bold: true
                                    color: save.prof > 0 ? theme.accent : theme.foreground
                                }
                            }
                        }
                    }
                    Label {
                        visible: page.section === "extras"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: win.subtle
                        font.pixelSize: 12
                        text: [qsTr("Passive Perception %1").arg(page.derived.passive || 10),
                               page.derived.spellcasting ? qsTr("Spell save DC %1").arg(page.derived.spellcasting.dc) : ""]
                              .filter(function (t) { return t !== "" }).join("  ·  ")
                    }

                    // Carried weight against what Strength can carry.
                    Label { visible: page.section === "gear"; Layout.topMargin: 6; text: qsTr("Carried"); font.bold: true }
                    Rectangle {
                        visible: page.section === "gear"
                        Layout.fillWidth: true
                        implicitHeight: 6
                        radius: 3
                        color: theme.colors.selection
                        Rectangle {
                            width: parent.width * Math.min(1, (page.derived.weightCarried || 0) / Math.max(1, page.derived.capacity || 1))
                            height: parent.height
                            radius: 3
                            color: (page.derived.weightCarried || 0) > (page.derived.capacity || 0) ? theme.colors.red : theme.accent
                        }
                    }
                    Label {
                        visible: page.section === "gear"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: win.subtle
                        font.pixelSize: 12
                        text: qsTr("%1 of %2 lb.").arg(Number(page.derived.weightCarried || 0).toLocaleString(Qt.locale(translator.language), "f", 1))
                                                     .arg(Number(page.derived.capacity || 0).toLocaleString(Qt.locale(translator.language), "f", 0))
                    }
                    Label {
                        visible: page.section === "gear"
                        Layout.fillWidth: true
                        text: qsTr("Attuned to %1 of 3").arg((page.derived.attuned || []).length)
                        color: win.subtle
                        font.pixelSize: 12
                    }

                    // Fighting styles: the class's choices in its rules, those
                    // it has with what they do, and how many it gets.
                    ColumnLayout {
                        id: styleSection
                        objectName: "styleSection"
                        readonly property var chosen: page.derived.styles || []
                        readonly property int count: page.derived.styleCount || 0
                        readonly property var options: {
                            const own = page.derived.styleOptions || []
                            const out = []
                            for (let i = 0; i < own.length; i++) out.push(String(own[i]))
                            // Any the character has beyond its class's, such as
                            // from a feat, stay listed to take back.
                            for (const s of chosen) if (out.indexOf(s.name) < 0) out.push(s.name)
                            return out
                        }
                        function has(name) { return chosen.some(function (s) { return s.name === name }) }
                        function onSheet(name) { return chosen.some(function (s) { return s.name === name && s.sheet }) }
                        visible: count > 0 || chosen.length > 0
                        Layout.fillWidth: true
                        Layout.topMargin: 6
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            Label { text: qsTr("Fighting style"); font.bold: true }
                            Label {
                                visible: styleSection.count > 0
                                text: qsTr("%1 of %2").arg(styleSection.chosen.length).arg(styleSection.count)
                                color: styleSection.chosen.length < styleSection.count ? theme.colors.yellow : win.subtle
                                font.pixelSize: 12
                            }
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 6
                            Repeater {
                                model: styleSection.options
                                delegate: Pill {
                                    required property var modelData
                                    text: modelData
                                    on: styleSection.has(modelData)
                                    // The sheet's own style is changed on the sheet.
                                    onClicked: if (!styleSection.onSheet(modelData)) backend.toggleStyle(modelData)
                                }
                            }
                        }
                        Repeater {
                            model: styleSection.chosen
                            delegate: Label {
                                required property var modelData
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                font.pixelSize: 12
                                text: (modelData.sheet ? qsTr("%1 (from the sheet): %2") : qsTr("%1: %2")).arg(modelData.name).arg(modelData.text)
                            }
                        }
                    }

                    Repeater {
                        model: page.derived.warnings || []
                        delegate: Label {
                            required property var modelData
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            font.pixelSize: 12
                            color: theme.colors.yellow
                            text: "• " + page.warningText(modelData)
                        }
                    }

                    Label {
                        Layout.topMargin: 6
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: win.subtle
                        font.pixelSize: 12
                        text: page.section === "extras" && page.hasSheet
                              ? (win.mouseMode ? qsTr("Hit points, saves, skills and speed come from the sheet. Write to the sheet adds the skills, saves, proficiencies, feats and traits added here, and the bonuses here count in the attacks and Armor Class it writes.") : qsTr("Hit points, saves, skills and speed come from the sheet. %1 adds the skills, saves, proficiencies, feats and traits added here, and the bonuses here count in the attacks and Armor Class it writes.").arg(win.k("writeSheet")))
                              : page.hasSheet
                              ? (win.mouseMode ? qsTr("Saved to the character list. Write to the sheet puts attacks, Armor Class, gear, coins, and what was added under Bonuses and traits on it.") : qsTr("Saved to the character list. Press %1 to write attacks, Armor Class, gear, coins, and what was added under Bonuses and traits to the sheet.").arg(win.k("writeSheet")))
                              : (win.mouseMode ? qsTr("Saved to the character list. Printable sheet, on the character's page, makes one.") : qsTr("Saved to the character list. Press %1 for a printable sheet.").arg(win.k("makeSheet")))
                    }
                }
            }
        }
    }

    function warningText(w) {
        const s = String(w)
        if (s === "armor-untrained") return qsTr("Not trained with this armor: disadvantage on Strength and Dexterity rolls, and no spells.")
        if (s === "shield-untrained") return qsTr("Not trained with shields.")
        if (s.startsWith("armor-strength:")) return qsTr("This armor needs Strength %1: speed drops by 10 feet.").arg(s.slice(15))
        if (s === "stealth-disadvantage") return qsTr("This armor gives disadvantage on Stealth checks.")
        if (s === "attunement-full") return qsTr("Only three items can be attuned at once.")
        if (s === "over-capacity") return qsTr("Carrying more than Strength allows.")
        if (s === "style-choose") return qsTr("A fighting style is still to choose, below.")
        return s
    }

    AddPicker { id: picker; section: page.section }
}
