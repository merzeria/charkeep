import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Something to carry: a weapon, armor, a shield, gear or a magic item from
// the rules, or anything else by name, including a weapon of one's own
// (a homebrew firearm, say) with its own damage.
Popup {
    id: picker
    objectName: "addPicker"

    // "gear" adds to what's carried; "extras" adds feats, proficiencies
    // and traits.
    property string section: "gear"
    readonly property string rules: backend.character.rules === "2024" ? "2024" : "2014"
    readonly property bool ownNumbers: (backend.character.pdf || "") === ""
                                       || ((backend.character.build || {}).skills !== undefined)
    property bool custom: false
    property bool ranged: false
    property bool finesse: false
    property bool martial: true
    readonly property string query: search.text.trim()
    readonly property var entries: section === "extras" ? extraEntries : gearEntries
    readonly property var extraEntries: {
        const q = query.toLowerCase()
        const out = []
        const take = function (kind, name, label, detail) {
            if (q === "" || label.toLowerCase().indexOf(q) >= 0) out.push({ kind: kind, name: name, label: label, detail: detail })
        }
        for (const f of backend.catalog.feats || []) {
            if (f.rules && f.rules !== rules) continue
            if (f.saveChoice) {
                for (const a of ["str", "dex", "con", "int", "wis", "cha"])
                    take("feat", f.name + " (" + win.abilityName(a) + ")", f.name + " (" + win.abilityName(a) + ")", qsTr("Feat"))
            } else {
                take("feat", f.name, f.name, qsTr("Feat"))
            }
        }
        const skills = ["acrobatics", "animalHandling", "arcana", "athletics", "deception", "history", "insight",
                        "intimidation", "investigation", "medicine", "nature", "perception", "performance",
                        "persuasion", "religion", "sleightOfHand", "stealth", "survival"]
        if (ownNumbers) {
            for (const k of skills) take("skill", k, win.skillName(k), qsTr("Skill proficiency"))
            for (const k of skills) take("expertise", k, win.skillName(k), qsTr("Expertise"))
            for (const a of ["str", "dex", "con", "int", "wis", "cha"]) take("save", a, win.abilityName(a), qsTr("Saving throw proficiency"))
        }
        for (const a of ["light", "medium", "heavy", "shields"])
            take("armor", a, ({ light: qsTr("Light armor"), medium: qsTr("Medium armor"), heavy: qsTr("Heavy armor"), shields: qsTr("Shields") })[a], qsTr("Armor training"))
        for (const w of [["simple", qsTr("Simple weapons")], ["martial", qsTr("Martial weapons")], ["firearms", qsTr("Firearms")]])
            take("weapon", w[0], w[1], qsTr("Weapon proficiency"))
        if (query !== "") {
            out.push({ kind: "trait", name: query, label: query, detail: qsTr("Add as a trait"), typed: true })
            out.push({ kind: "feat", name: query, label: query, detail: qsTr("Add as a feat"), typed: true })
            out.push({ kind: "tool", name: query, label: query, detail: qsTr("Add as a tool proficiency"), typed: true })
            out.push({ kind: "language", name: query, label: query, detail: qsTr("Add as a language"), typed: true })
            out.push({ kind: "weapon", name: query, label: query, detail: qsTr("Add as a weapon proficiency"), typed: true })
        }
        return out
    }
    readonly property var gearEntries: {
        const q = query.toLowerCase()
        const r = rules
        const out = []
        // The description is searched too, so "firearm" or "gunslinger"
        // finds every gun.
        const take = function (kind, name, detail) {
            if (q === "" || name.toLowerCase().indexOf(q) >= 0 || detail.toLowerCase().indexOf(q) >= 0)
                out.push({ kind: kind, name: name, detail: detail })
        }
        for (const w of backend.catalog.weapons || []) {
            if (w.rules !== "both" && w.rules !== r) continue
            const firearm = (w.properties || []).indexOf("firearm") >= 0
            const kind = [w.damage, w.type, w.category === "martial" ? qsTr("martial") : qsTr("simple")].filter(function (s) { return s }).join(" ")
            const detail = firearm ? qsTr("%1, firearm").arg(kind) : kind
            take("weapon", w.name, w.source === "Gunslinger" ? qsTr("%1, from the Gunslinger").arg(detail)
                                   : w.source ? qsTr("%1, from the Dungeon Master's Guide").arg(detail) : detail)
        }
        for (const a of backend.catalog.armor || [])
            take("armor", a.name, qsTr("AC %1, %2").arg(a.base).arg(a.type === "light" ? qsTr("light") : a.type === "medium" ? qsTr("medium") : qsTr("heavy")))
        take("shield", qsTr("Shield"), qsTr("+2 Armor Class"))
        for (const m of backend.catalog.magicItems || [])
            take("magic", m.name, m.attunement ? qsTr("Magic item, needs attunement") : qsTr("Magic item"))
        for (const g of backend.catalog.gear || [])
            take("gear", g.name, qsTr("Gear"))
        // The wikis' and Open5e's magic items, once something is typed: there
        // are thousands.
        if (q.length >= 2) {
            for (const w of backend.catalogs["items-" + r] || []) {
                if (out.length >= 300) break
                const what = [w.rarity || w.type || "", w.attunement ? qsTr("needs attunement") : ""].filter(function (s) { return s }).join(", ")
                const detail = what ? qsTr("Magic item, %1 · %2").arg(what).arg(win.sourceName(w))
                                    : qsTr("Magic item · %1").arg(win.sourceName(w))
                if (q === "" || w.name.toLowerCase().indexOf(q) >= 0)
                    out.push({ kind: "catalogmagic", name: w.name, detail: detail, entry: w })
            }
        }
        if (query !== "") {
            out.push({ kind: "gear", name: query, detail: qsTr("Add as gear"), typed: true })
            out.push({ kind: "magic", name: query, detail: qsTr("Add as a magic item"), typed: true })
            out.push({ kind: "custom", name: query, detail: qsTr("Add as a weapon of your own…"), typed: true })
        }
        return out
    }

    function choose() {
        const e = entries[list.currentIndex]
        if (!e) return
        if (e.kind === "custom") {
            custom = true
            damage.forceActiveFocus()
            return
        }
        if (section === "extras") backend.addExtra({ kind: e.kind, name: e.name })
        else if (e.kind === "catalogmagic") backend.addCatalogItem(e.entry)
        else backend.addEquipment({ kind: e.kind, name: e.name })
        close()
    }
    function addCustom() {
        const props = []
        if (finesse) props.push("finesse")
        for (const p of extra.text.split(","))
            if (p.trim() !== "") props.push(p.trim())
        backend.addEquipment({ kind: "weapon", name: query, custom: {
            damage: damage.text.trim(), type: damageType.text.trim(), ranged: ranged,
            category: martial ? "martial" : "simple", properties: props } })
        close()
    }

    anchors.centerIn: Overlay.overlay
    width: Math.min(560, Overlay.overlay ? Overlay.overlay.width - 80 : 560)
    height: Math.min(560, Overlay.overlay ? Overlay.overlay.height - 80 : 560)
    modal: true
    focus: true
    padding: 20
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        radius: theme.radius
    }
    onOpened: {
        if (section === "gear") backend.loadCatalog("items", rules)
        custom = false
        search.text = ""
        list.currentIndex = 0
        search.forceActiveFocus()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        Label {
            text: picker.custom ? qsTr("A weapon of your own: %1").arg(picker.query)
                  : picker.section === "extras" ? qsTr("Add a feat, proficiency or trait") : qsTr("Add to what's carried")
            textFormat: Text.PlainText
            font.pixelSize: 18
            font.bold: true
        }
        TextField {
            id: search
            objectName: "addSearch"
            Layout.fillWidth: true
            visible: !picker.custom
            placeholderText: picker.section === "extras" ? qsTr("Search, or type a trait, tool or language to add it")
                                                         : qsTr("Search, or type anything to add it by name")
            Material.roundedScale: theme.radius
            onTextChanged: list.currentIndex = 0
            Keys.onUpPressed: list.currentIndex = Math.max(0, list.currentIndex - 1)
            Keys.onDownPressed: list.currentIndex = Math.min(list.count - 1, list.currentIndex + 1)
            Keys.onReturnPressed: picker.choose()
            Keys.onEnterPressed: picker.choose()
        }
        ListView {
            id: list
            objectName: "addList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !picker.custom
            clip: true
            spacing: 2
            model: picker.entries
            highlightMoveDuration: 0
            ScrollBar.vertical: ScrollBar { }
            delegate: Rectangle {
                id: option
                required property var modelData
                required property int index
                width: ListView.view.width
                height: optionColumn.implicitHeight + 12
                radius: Math.min(4, theme.radius)
                color: index === list.currentIndex ? theme.colors.selection : "transparent"
                RowLayout {
                    id: optionColumn
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    Label {
                        Layout.fillWidth: true
                        text: option.modelData.typed ? "“" + option.modelData.name + "”" : (option.modelData.label || option.modelData.name)
                        textFormat: Text.PlainText
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    Label {
                        text: option.modelData.detail
                        textFormat: Text.PlainText
                        color: win.subtle
                        font.pixelSize: 12
                    }
                }
                TapHandler {
                    onTapped: {
                        list.currentIndex = option.index
                        picker.choose()
                    }
                }
            }
        }

        // A weapon of one's own: its numbers.
        GridLayout {
            Layout.fillWidth: true
            visible: picker.custom
            columns: 2
            columnSpacing: 16
            rowSpacing: 10

            Label { text: qsTr("Damage") }
            TextField {
                id: damage
                objectName: "customDamage"
                Layout.fillWidth: true
                placeholderText: qsTr("Dice, like 1d10")
                validator: RegularExpressionValidator { regularExpression: /^(\d{1,2}d\d{1,3}|\d{1,3})$/ }
                Material.roundedScale: theme.radius
                Keys.onReturnPressed: damageType.forceActiveFocus()
                Keys.onEnterPressed: damageType.forceActiveFocus()
            }
            Label { text: qsTr("Damage type") }
            TextField {
                id: damageType
                Layout.fillWidth: true
                placeholderText: qsTr("piercing, slashing, fire…")
                Material.roundedScale: theme.radius
                Keys.onReturnPressed: if (damage.acceptableInput) picker.addCustom()
                Keys.onEnterPressed: if (damage.acceptableInput) picker.addCustom()
            }
            Label { text: qsTr("Kind") }
            Flow {
                Layout.fillWidth: true
                spacing: 6
                Pill { text: qsTr("Melee"); on: !picker.ranged; onClicked: picker.ranged = false }
                Pill { text: qsTr("Ranged"); on: picker.ranged; onClicked: picker.ranged = true }
                Pill { text: qsTr("Simple"); on: !picker.martial; onClicked: picker.martial = false }
                Pill { text: qsTr("Martial"); on: picker.martial; onClicked: picker.martial = true }
                Pill { text: qsTr("Finesse"); on: picker.finesse; onClicked: picker.finesse = !picker.finesse }
            }
            Label { text: qsTr("Properties") }
            TextField {
                id: extra
                Layout.fillWidth: true
                placeholderText: qsTr("firearm, loading, ammunition (30/90)…")
                Material.roundedScale: theme.radius
            }
        }
        Item { Layout.fillHeight: true; visible: picker.custom }

        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: picker.custom ? qsTr("Give a gun the firearm property, and Firearms training counts for it.")
                                    : (win.mouseMode ? "" : qsTr("↑ ↓ to choose, Enter to add, Esc to close"))
                color: win.subtle
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
            Button {
                visible: picker.custom
                text: qsTr("Back")
                flat: true
                Material.roundedScale: theme.radius
                onClicked: { picker.custom = false; search.forceActiveFocus() }
            }
            Button {
                visible: picker.custom
                enabled: damage.acceptableInput
                text: qsTr("Add weapon")
                highlighted: true
                Material.roundedScale: theme.radius
                onClicked: picker.addCustom()
            }
        }
    }
}
