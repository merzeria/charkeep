import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1040
    height: 720
    minimumWidth: 800
    minimumHeight: 560
    visible: true
    title: "Character Keeper"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color subtle: Qt.alpha(theme.foreground, 0.62)
    readonly property color surface: theme.colors.lighter_background || theme.colors.selection
    readonly property var character: backend.character
    // The app's settings: keyboard or mouse, and the keys.
    readonly property var settings: backend.settings
    readonly property var keys: settings.keys
    readonly property bool mouseMode: settings.mouseMode
    // An action's key as it reads, such as "Ctrl+P", or several together.
    // Read from the keys themselves, so a binding follows a change.
    function k(...ids) {
        const keys = win.keys
        return ids.map(function (id) { return keys[id] !== undefined ? win.settings.keyText(id) : id }).join("  ")
    }
    // A button's key, after its words: "  (E)", or nothing in mouse mode.
    function hint(id) { return mouseMode ? "" : "  (" + k(id) + ")" }
    function fixedHint(text) { return mouseMode ? "" : "  (" + text + ")" }
    // The pages, by their view, as the page menu names them.
    function pageName(v) {
        return ({ overview: qsTr("Character"), equipment: mode === "extras" ? qsTr("Bonuses and traits") : qsTr("Equipment"),
                  features: qsTr("Features"), spells: qsTr("Spells"), party: qsTr("Party"), log: qsTr("Session log"),
                  settings: qsTr("Settings"), empty: qsTr("Characters"), wizard: qsTr("Level up"),
                  builder: qsTr("New character") })[v] || ""
    }
    function go(page) { mode = mode === page && page !== "overview" ? "overview" : page }
    // What the window shows: the builder, a level-up, a character's
    // equipment, or the character.
    property string mode: "overview"
    // The sheet's features are read whenever its character is opened, so a
    // fighting style it names counts in the attacks without the Features
    // page having been seen.
    readonly property string sheetPdf: (backend.character || {}).pdf || ""
    onSheetPdfChanged: if (sheetPdf !== "") Qt.callLater(backend.loadTraits)
    Component.onCompleted: if (sheetPdf !== "") Qt.callLater(backend.loadTraits)
    readonly property string view: builder.active ? "builder" : backend.leveling ? "wizard"
                                   : mode === "party" ? "party"
                                   : mode === "log" ? "log"
                                   : mode === "settings" ? "settings"
                                   : backend.current < 0 ? "empty" : mode === "extras" ? "equipment" : mode
    readonly property var page: view === "builder" ? builderView.loader.item
                              : view === "wizard" ? wizardLoader.item
                              : view === "equipment" ? equipmentView
                              : view === "features" ? featuresView
                              : view === "spells" ? spellsView
                              : view === "party" ? partyView
                              : view === "log" ? sessionsView
                              : view === "settings" ? settingsView : null
    // Letter keys are off while a text field has the keyboard, or typing a
    // spell's name would roll hit points.
    readonly property bool typing: activeFocusItem instanceof TextInput || activeFocusItem instanceof TextEdit
    readonly property bool asking: settingsView.capturing || settingsView.asking || pageMenu.opened || help.opened || quitDialog.opened || pictureView.opened || (equipmentView.picking === true) || overviewPage.asking || featuresView.asking || spellsView.asking || partyView.asking || rulesReference.opened
    readonly property bool hasSheet: (character.pdf || "") !== ""

    function abilityName(key) {
        return ({ str: qsTr("Strength"), dex: qsTr("Dexterity"), con: qsTr("Constitution"),
                  int: qsTr("Intelligence"), wis: qsTr("Wisdom"), cha: qsTr("Charisma") })[key] || key
    }
    function abilityShort(key) {
        return ({ str: qsTr("STR"), dex: qsTr("DEX"), con: qsTr("CON"),
                  int: qsTr("INT"), wis: qsTr("WIS"), cha: qsTr("CHA") })[key] || key
    }
    function stepTitle(step) {
        return ({ "class": qsTr("Class"), skill: qsTr("Skill"), mastery: qsTr("Mastery"), hp: qsTr("Hit points"), asi: qsTr("Ability or feat"), subclass: qsTr("Subclass"),
                  spells: qsTr("Spells"), review: qsTr("Review"), basics: qsTr("Name and class"),
                  species: qsTr("Species"), background: qsTr("Background"), abilities: qsTr("Abilities"),
                  bonuses: qsTr("Increases"), skills: qsTr("Skills"), style: qsTr("Fighting style"), equipment: qsTr("Equipment") })[step] || step
    }
    // Where a catalog entry is from: its book or setting, and the site.
    function sourceName(e) {
        const site = ({ fandom: qsTr("D&D 5e Wiki"), wikidot: "dnd2024.wikidot.com", open5e: "Open5e" })[e.from] || ""
        return e.group && e.group !== "D&D 5e Wiki" ? qsTr("%1, %2").arg(e.group).arg(site) : site
    }
    function skillName(key) {
        return ({ acrobatics: qsTr("Acrobatics"), animalHandling: qsTr("Animal Handling"), arcana: qsTr("Arcana"),
                  athletics: qsTr("Athletics"), deception: qsTr("Deception"), history: qsTr("History"),
                  insight: qsTr("Insight"), intimidation: qsTr("Intimidation"), investigation: qsTr("Investigation"),
                  medicine: qsTr("Medicine"), nature: qsTr("Nature"), perception: qsTr("Perception"),
                  performance: qsTr("Performance"), persuasion: qsTr("Persuasion"), religion: qsTr("Religion"),
                  sleightOfHand: qsTr("Sleight of Hand"), stealth: qsTr("Stealth"), survival: qsTr("Survival") })[key] || key
    }
    function className(name) {
        return ({ Artificer: qsTr("Artificer"), Barbarian: qsTr("Barbarian"), Bard: qsTr("Bard"), Cleric: qsTr("Cleric"),
                  Druid: qsTr("Druid"), Fighter: qsTr("Fighter"), Monk: qsTr("Monk"), Paladin: qsTr("Paladin"),
                  Ranger: qsTr("Ranger"), Rogue: qsTr("Rogue"), Sorcerer: qsTr("Sorcerer"), Warlock: qsTr("Warlock"),
                  Wizard: qsTr("Wizard"), "Blood Hunter": qsTr("Blood Hunter"), Mystic: qsTr("Mystic") })[name] || name
    }
    function signed(n) { return n >= 0 ? "+" + n : String(n) }
    function fileName(path) { return String(path || "").split("/").pop() }
    function errorText(code) {
        switch (code) {
        case "python": return qsTr("Character Keeper needs Python 3 to read and write sheets, and it isn't installed.")
        case "missing-pypdf": return qsTr("Reading PDF sheets needs pypdf. Install it with your package manager (python-pypdf on Arch, python3-pypdf on Debian and Fedora) or with: pip install pypdf")
        case "wiki-unavailable": return qsTr("The wiki couldn't be reached. Check the connection and try again.")
        case "no-such-page": return qsTr("Nothing by that name on the wikis. Try a link to its page instead.")
        case "bad-link": return qsTr("Links can go to dnd5e.wikidot.com, dnd2024.wikidot.com, dandwiki.com or dnd-5e.fandom.com.")
        case "not-found": return qsTr("The sheet isn't where it was: %1").arg(win.character.pdf || "")
        case "unreadable": case "no-form": case "too-big": return qsTr("This PDF can't be read as a character sheet.")
        case "write-failed": return qsTr("The sheet couldn't be saved. Is it read-only, or is its folder?")
        case "changed": return qsTr("The sheet changed in another program while this was saving, so nothing was written. Try again.")
        case "store": return qsTr("The character list couldn't be saved.")
        case "unknown-class": return qsTr("The wiki has no class called “%1”.").arg(win.character.className || "")
        case "no-spell-list": return qsTr("The wiki has no spell list for this class.")
        case "attunement-full": return qsTr("Only three magic items can be attuned at once. End an attunement first.")
        case "offline": return qsTr("The blank sheet couldn't be downloaded from Wizards of the Coast. Check the connection and try again.")
        case "blank-sheet-changed": return qsTr("The blank sheet from Wizards of the Coast isn't the one Character Keeper knows, so it wasn't used.")
        case "no-folder": case "exists": return qsTr("The printable sheet couldn't be saved in Documents/CharKeep.")
        case "card": return qsTr("The character card couldn't be saved in Documents/CharKeep.")
        case "store-full": return qsTr("The character list is full: 50 characters.")
        case "file-chooser": return qsTr("The desktop's file chooser couldn't be opened.")
        case "not-shared": return qsTr("That file isn't a character shared from Character Keeper, or it's damaged.")
        default: return qsTr("Something went wrong (%1).").arg(code)
        }
    }
    function noteText(note) {
        const n = String(note)
        if (n === "ac") return qsTr("Dexterity changed: check your Armor Class, which depends on your armor.")
        if (n === "no-sheet") return qsTr("No sheet is linked, so this was saved to the character list only.")
        if (n === "slots") return qsTr("This sheet has no spell slot boxes; write the new slots in yourself.")
        if (n === "features") return qsTr("This sheet has no features box; the new features weren't written.")
        if (n === "hp") return qsTr("The sheet's maximum hit points weren't a number, so they were left alone.")
        if (n === "spells" || n === "spells-full") return qsTr("There was no room for the new spells on the sheet.")
        if (n.startsWith("spell-full:")) return qsTr("No free line for %1 on the sheet.").arg(n.slice(11))
        if (n.startsWith("weapon:")) return qsTr("%1 could use Strength or Dexterity: check its attack and damage.").arg(n.slice(7))
        if (n.startsWith("skill-")) return qsTr("The sheet has no box for %1; mark it yourself.").arg(skillName(n.slice(6)))
        if (n.startsWith("ability-")) return qsTr("The sheet has no %1 score to raise.").arg(abilityName(n.slice(8)))
        if (n === "attacks-full") return qsTr("Not every attack fit on the sheet.")
        if (n === "items-full") return qsTr("Not every item fit on the sheet's equipment list.")
        return n
    }
    function primary() {
        if (builder.active) builder.next()
        else if (backend.leveling) backend.next()
        else if (view === "equipment") equipmentView.add()
        else if (view === "party") partyView.nextTurn()
        else if (backend.targetLevel > 0) backend.startLevelUp()
    }
    function back() {
        if (builder.active) builder.back()
        else if (backend.leveling) backend.back()
        else if (view === "equipment" || view === "features" || view === "spells" || view === "party" || view === "log" || view === "settings") mode = "overview"
        else backend.dismissNotice()
    }
    function newCharacter() {
        mode = "overview"
        builder.start()
    }
    function tryQuit() {
        if (backend.leveling || builder.active) quitDialog.open()
        else Qt.quit()
    }
    readonly property bool free: !typing && !asking && !builder.active && !backend.leveling
    function call(name, argument) {
        if (win.page && typeof win.page[name] === "function") win.page[name](argument)
    }

    Shortcut { sequence: win.keys.help; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: win.keys.quit; enabled: !win.typing && !win.asking; onActivated: win.tryQuit() }
    // The new character's starting level.
    Shortcut {
        sequences: ["+", "="]
        enabled: !win.typing && !win.asking && builder.active && builder.stepName === "basics"
        onActivated: builder.set("startLevel", (builder.draft.startLevel || 1) + 1)
    }
    Shortcut {
        sequence: "-"
        enabled: !win.typing && !win.asking && builder.active && builder.stepName === "basics"
        onActivated: builder.set("startLevel", (builder.draft.startLevel || 1) - 1)
    }
    Shortcut { sequence: "Space"; enabled: !win.typing && !win.asking; onActivated: win.primary() }
    Shortcut {
        sequence: "Escape"
        enabled: !win.asking
        onActivated: {
            if (win.typing) {
                win.call("leaveSearch")
                listPane.forceActiveFocus()
            }
            else if (backend.error !== "") backend.clearError()
            else win.back()
        }
    }
    Shortcut {
        sequence: "Up"
        enabled: !win.asking
        onActivated: win.page ? win.call("move", -1) : backend.current = Math.max(0, backend.current - 1)
    }
    Shortcut {
        sequence: "Down"
        enabled: !win.asking
        onActivated: win.page ? win.call("move", 1)
                              : backend.current = Math.min(backend.characters.length - 1, backend.current + 1)
    }
    Shortcut { sequence: "Left"; enabled: !win.typing && !win.asking && win.page !== null; onActivated: win.call("adjust", win.rightToLeft ? 1 : -1) }
    Shortcut { sequence: "Right"; enabled: !win.typing && !win.asking && win.page !== null; onActivated: win.call("adjust", win.rightToLeft ? -1 : 1) }
    Shortcut { sequence: "Shift+Left"; enabled: !win.typing && !win.asking && win.view === "equipment"; onActivated: win.call("adjust", win.rightToLeft ? 10 : -10) }
    Shortcut { sequence: "Shift+Right"; enabled: !win.typing && !win.asking && win.view === "equipment"; onActivated: win.call("adjust", win.rightToLeft ? -10 : 10) }
    Shortcut { sequence: "Return"; enabled: !win.typing && !win.asking; onActivated: win.page ? win.call("choose") : win.primary() }
    Shortcut { sequence: "Enter"; enabled: !win.typing && !win.asking; onActivated: win.page ? win.call("choose") : win.primary() }
    Shortcut { sequence: win.keys.hpAverage; enabled: !win.typing && backend.leveling && backend.stepName === "hp"; onActivated: backend.chooseHp("average") }
    Shortcut { sequence: win.keys.hpRoll; enabled: !win.typing && backend.leveling && backend.stepName === "hp"; onActivated: backend.chooseHp("roll") }
    Shortcut { sequence: win.keys.rollAbilities; enabled: !win.typing && !win.asking && builder.active && builder.stepName === "abilities"; onActivated: builder.roll() }
    Shortcut { sequence: win.keys.add; enabled: !win.typing && !win.asking && win.view === "equipment"; onActivated: equipmentView.add() }
    Shortcut { sequence: win.keys.add; enabled: win.free && win.view === "features"; onActivated: featuresView.add() }
    Shortcut { sequence: win.keys.filter; enabled: win.free && win.view === "features"; onActivated: featuresView.toggleHidden() }
    Shortcut { sequence: "Delete"; enabled: win.free && win.view === "features"; onActivated: featuresView.remove() }
    Shortcut { sequence: "Backspace"; enabled: win.free && win.view === "features"; onActivated: featuresView.remove() }
    Shortcut { sequence: win.keys.equipment; enabled: win.free && backend.current >= 0; onActivated: win.mode = win.mode === "equipment" ? "overview" : "equipment" }
    Shortcut { sequence: win.keys.extras; enabled: win.free && backend.current >= 0; onActivated: win.mode = win.mode === "extras" ? "overview" : "extras" }
    // F is the level-up's feat switch while levelling, and the features otherwise.
    Shortcut {
        sequence: win.keys.features
        enabled: win.free && backend.current >= 0 && !backend.leveling && !builder.active
        onActivated: win.mode = win.mode === "features" ? "overview" : "features"
    }
    Shortcut { sequence: win.keys.spells; enabled: win.free && backend.current >= 0; onActivated: win.mode = win.mode === "spells" ? "overview" : "spells" }
    Shortcut { sequence: win.keys.add; enabled: win.free && win.view === "spells"; onActivated: spellsView.add() }
    Shortcut { sequence: win.keys.prepare; enabled: win.free && win.view === "spells"; onActivated: spellsView.togglePrepared() }
    Shortcut { sequence: win.keys.filter; enabled: win.free && win.view === "spells"; onActivated: spellsView.toggleOnlyPrepared() }
    Shortcut { sequence: "Delete"; enabled: win.free && win.view === "spells"; onActivated: spellsView.remove() }
    Shortcut { sequence: "Backspace"; enabled: win.free && win.view === "spells"; onActivated: spellsView.remove() }
    // The party and the fight.
    Shortcut {
        sequence: win.keys.party
        enabled: win.free && win.view !== "equipment" && win.view !== "spells"
        onActivated: win.mode = win.mode === "party" ? "overview" : "party"
    }
    Shortcut { sequence: win.keys.previousTurn; enabled: win.free && win.view === "party"; onActivated: partyView.previousTurn() }
    // The session log.
    Shortcut { sequence: win.keys.log; enabled: win.free; onActivated: win.go("log") }
    Shortcut { sequence: win.keys.settings; enabled: win.free; onActivated: win.go("settings") }
    Shortcut { sequence: "Delete"; enabled: win.free && win.view === "settings"; onActivated: settingsView.remove() }
    Shortcut { sequence: "Backspace"; enabled: win.free && win.view === "settings"; onActivated: settingsView.remove() }
    Shortcut { sequence: win.keys.add; enabled: win.free && win.view === "log"; onActivated: sessionsView.focusNote() }
    Shortcut { sequence: "Delete"; enabled: win.free && win.view === "log"; onActivated: sessionsView.remove() }
    Shortcut { sequence: "Backspace"; enabled: win.free && win.view === "log"; onActivated: sessionsView.remove() }
    Shortcut { sequence: win.keys.restore; enabled: win.free && win.view === "log"; onActivated: backend.sessionLog.restore() }
    Shortcut { sequence: win.keys.add; enabled: win.free && win.view === "party"; onActivated: partyView.addMonsters() }
    Shortcut { sequence: win.keys.rollInitiative; enabled: win.free && win.view === "party"; onActivated: backend.encounter.rollInitiative() }
    Shortcut { sequence: win.keys.hp; enabled: win.free && win.view === "party"; onActivated: partyView.focusHp() }
    Shortcut { sequence: win.keys.conditions; enabled: win.free && win.view === "party"; onActivated: partyView.openConditions() }
    Shortcut { sequence: win.keys.groupRoll; enabled: win.free && win.view === "party"; onActivated: partyView.openGroupRoll() }
    Shortcut { sequence: win.keys.concentration; enabled: win.free && win.view === "party"; onActivated: partyView.focusConcentration() }
    Shortcut { sequence: win.keys.reference; enabled: win.free; onActivated: rulesReference.open() }
    Shortcut { sequence: "Delete"; enabled: win.free && win.view === "party"; onActivated: partyView.removeChosen() }
    Shortcut { sequence: "Backspace"; enabled: win.free && win.view === "party"; onActivated: partyView.removeChosen() }
    // Ctrl+P prints what's in view: the spells as cards, or the character.
    Shortcut {
        sequence: win.keys.print
        enabled: !win.asking && !builder.active && !backend.leveling && backend.current >= 0
                 && backend.loading.indexOf("card") < 0 && backend.loading.indexOf("spellcards") < 0
        onActivated: win.view === "spells" ? spellsView.printCards() : backend.makeCard()
    }
    Shortcut { sequence: win.keys.share; enabled: win.free && backend.current >= 0 && !builder.active && !backend.leveling; onActivated: backend.shareCharacter() }
    Shortcut { sequence: win.keys.newCharacter; enabled: win.free; onActivated: win.newCharacter() }
    Shortcut { sequence: win.keys.addFromPdf; enabled: win.free; onActivated: backend.addFromPdf() }
    Shortcut { sequence: win.keys.hp; enabled: win.free && win.view === "overview" && backend.current >= 0; onActivated: overviewPage.focusHp() }
    Shortcut { sequence: win.keys.xp; enabled: win.free && win.view === "overview" && backend.current >= 0; onActivated: overviewPage.focusXp() }
    Shortcut { sequence: win.keys.longRest; enabled: win.free && backend.current >= 0; onActivated: backend.longRest() }
    Shortcut { sequence: win.keys.deathSave; enabled: win.free && win.view === "overview" && overviewPage.down; onActivated: overviewPage.rollDeathSave() }
    Shortcut { sequence: win.keys.conditions; enabled: win.free && win.view === "overview" && backend.current >= 0; onActivated: overviewPage.openConditions() }
    Shortcut { sequence: win.keys.characters; enabled: !win.typing && !win.asking; onActivated: backend.listOpen = !backend.listOpen }
    Shortcut { sequence: win.keys.shortRest; enabled: win.free && win.view === "overview" && backend.current >= 0; onActivated: overviewPage.openShortRest() }
    // 1 to 9 use one of the character's first nine resources.
    Instantiator {
        model: 9
        delegate: Shortcut {
            required property int index
            sequence: String(index + 1)
            enabled: win.free && win.view === "overview" && index < overviewPage.resourceList.length
            onActivated: overviewPage.useResource(index)
        }
    }
    Shortcut { sequence: win.keys.guide; enabled: win.free && backend.guideUrl !== ""; onActivated: backend.openGuide() }
    Shortcut { sequence: win.keys.makeSheet; enabled: win.free && backend.current >= 0 && backend.loading.indexOf("fill") < 0; onActivated: backend.makeSheet() }
    Shortcut { sequence: win.keys.writeSheet; enabled: win.free && win.hasSheet && backend.loading.indexOf("apply") < 0; onActivated: backend.writeEquipment() }
    Shortcut { sequence: win.keys.attune; enabled: win.free && win.view === "equipment"; onActivated: equipmentView.attune() }
    Shortcut { sequence: win.keys.proficient; enabled: win.free && win.view === "equipment"; onActivated: equipmentView.toggleProficient() }
    Shortcut { sequence: "Delete"; enabled: win.free && win.view === "equipment"; onActivated: equipmentView.remove() }
    Shortcut { sequence: "Backspace"; enabled: win.free && win.view === "equipment"; onActivated: equipmentView.remove() }
    Shortcut {
        sequence: win.keys.featToggle
        enabled: !win.typing && backend.stepName === "asi"
        onActivated: backend.setAsiMode(backend.choices.asiMode === "feat" ? "scores" : "feat")
    }
    Shortcut { sequence: win.keys.search; enabled: !win.typing && (backend.leveling || builder.active || win.view === "features" || win.view === "spells"); onActivated: win.call("focusSearch") }
    Shortcut { sequence: win.keys.openSheet; enabled: win.free && win.hasSheet; onActivated: backend.openSheet() }
    Shortcut { sequence: win.keys.pictures; enabled: win.free && backend.current >= 0 && win.view !== "features" && win.view !== "spells"; onActivated: pictureView.open() }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            anchors.fill: parent
            spacing: 0

            // The characters, as the bar plugin keeps them.
            // C hides it, to give the page the room; ↑ ↓ still switch.
            Rectangle {
                id: listPane
                objectName: "listPane"
                visible: backend.listOpen
                Layout.preferredWidth: 250
                Layout.fillHeight: true
                color: win.surface
                focus: true
                activeFocusOnTab: false

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            Layout.leftMargin: 8
                            Layout.fillWidth: true
                            text: qsTr("Characters")
                            font.pixelSize: 13
                            font.bold: true
                            color: win.subtle
                        }
                        Button {
                            objectName: "hideListButton"
                            text: (qsTr("Hide") + win.hint("characters"))
                            flat: true
                            font.pixelSize: 12
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.listOpen = false
                        }
                    }

                    ListView {
                        id: characterList
                        objectName: "characterList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.bottomMargin: 96
                        clip: true
                        spacing: 2
                        model: backend.characters
                        currentIndex: backend.current
                        enabled: !backend.leveling && !builder.active
                        opacity: backend.leveling || builder.active ? 0.5 : 1
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            width: ListView.view.width
                            height: 58
                            radius: Math.min(4, theme.radius)
                            color: index === backend.current ? theme.colors.selection : "transparent"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 12
                                spacing: 10

                            Portrait {
                                size: 38
                                name: modelData.name
                                source: (modelData.pictures || {}).token || ""
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                spacing: 2

                                Item { Layout.fillHeight: true }
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label {
                                        Layout.fillWidth: true
                                        text: modelData.name
                                        textFormat: Text.PlainText
                                        font.bold: true
                                        elide: Text.ElideRight
                                    }
                                    Rectangle {
                                        visible: modelData.due
                                        implicitWidth: dueLabel.implicitWidth + 12
                                        implicitHeight: dueLabel.implicitHeight + 4
                                        radius: Math.min(4, theme.radius)
                                        color: theme.accent
                                        Label {
                                            id: dueLabel
                                            anchors.centerIn: parent
                                            text: qsTr("Level %1").arg(modelData.levelNow)
                                            font.pixelSize: 11
                                            font.bold: true
                                            color: theme.accentForeground
                                        }
                                    }
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: backend.classLine(modelData)
                                          + (modelData.subclass && modelData.subclass.name ? " · " + modelData.subclass.name : "")
                                    textFormat: Text.PlainText
                                    color: win.subtle
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }
                                Item { Layout.fillHeight: true }
                            }
                            }
                            MouseArea {
                                anchors.fill: parent
                                onClicked: backend.current = index
                            }
                        }
                    }
                }

                Button {
                    objectName: "addFromPdfButton"
                    anchors.bottom: newCharacterButton.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    text: (qsTr("Add from PDF") + win.hint("addFromPdf"))
                    flat: true
                    enabled: !builder.active && !backend.leveling
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: backend.addFromPdf()
                }
                Button {
                    id: newCharacterButton
                    objectName: "newCharacterButton"
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: 12
                    text: (qsTr("New character") + win.hint("newCharacter"))
                    flat: true
                    enabled: !builder.active && !backend.leveling
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: win.newCharacter()
                }

                Label {
                    anchors.centerIn: parent
                    width: parent.width - 40
                    visible: backend.characters.length === 0
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("No characters yet")
                    color: win.subtle
                }
            }

            // One character: what's next for it, or the level-up in progress.
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 28
                    anchors.topMargin: 10
                    spacing: 18

                    // The page menu: every page, the settings, help and
                    // quitting, a click away.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Button {
                            id: pageMenuButton
                            objectName: "pageMenuButton"
                            text: "☰  " + win.pageName(win.view) + "  ▾"
                            flat: true
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: pageMenu.opened ? pageMenu.close() : pageMenu.popup(pageMenuButton, 0, pageMenuButton.height)
                        }
                        // Trying the app: say so, and the way back.
                        RowLayout {
                            objectName: "sampleNotice"
                            visible: backend.sample
                            Layout.leftMargin: 8
                            spacing: 2
                            Label {
                                Layout.rightMargin: 6
                                text: qsTr("Sample party: made-up characters, kept apart from yours")
                                color: theme.accent
                                font.bold: true
                                elide: Text.ElideRight
                                Layout.maximumWidth: 420
                            }
                            Button {
                                objectName: "leaveSampleButton"
                                text: qsTr("Leave the sample")
                                flat: true
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.leaveSample()
                            }
                        }
                        Item { Layout.fillWidth: true }
                        // A newer Character Keeper is out: where to get it, until dismissed.
                        RowLayout {
                            objectName: "updateNotice"
                            visible: backend.updates.available
                            spacing: 2
                            Label {
                                Layout.rightMargin: 6
                                text: qsTr("Character Keeper %1 is out").arg(backend.updates.latest)
                                color: theme.accent
                                font.bold: true
                            }
                            Button {
                                objectName: "updateDownloadButton"
                                text: qsTr("Download")
                                flat: true
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.updates.openDownload()
                            }
                            Button {
                                objectName: "updateDismissButton"
                                text: qsTr("Not now")
                                flat: true
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.updates.dismiss()
                            }
                        }
                        Button {
                            objectName: "showListButton"
                            visible: !backend.listOpen
                            text: qsTr("Characters") + win.hint("characters")
                            flat: true
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.listOpen = true
                        }
                    }

                    // The character's name and where its sheet is, with the
                    // page's buttons beside it, or under it when it's narrow.
                    GridLayout {
                        id: header
                        Layout.fillWidth: true
                        visible: backend.current >= 0 && !builder.active && win.view !== "party" && win.view !== "log" && win.view !== "settings"
                        columns: width >= actions.rowWidth + (backend.listOpen ? 280 : 420) ? 2 : 1
                        rowSpacing: 8
                        columnSpacing: 16

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            // The portrait: a click (or V) shows the pictures.
                            Portrait {
                                objectName: "headerPortrait"
                                size: 64
                                name: win.character.name || ""
                                source: (win.character.pictures || {}).token || ""
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    enabled: !builder.active
                                    onClicked: pictureView.open()
                                }
                                ToolTip.visible: portraitHover.hovered
                                ToolTip.text: (qsTr("Pictures") + win.hint("pictures"))
                                ToolTip.delay: 600
                                HoverHandler { id: portraitHover }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 120
                                spacing: 2
                                Label {
                                    objectName: "characterName"
                                    Layout.fillWidth: true
                                    text: win.character.name || ""
                                    textFormat: Text.PlainText
                                    font.pixelSize: 28
                                    font.bold: true
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: [backend.classLine(win.character),
                                           win.character.subclass && win.character.subclass.name ? win.character.subclass.name : "",
                                           win.character.rules === "2024" ? qsTr("2024 rules") : qsTr("2014 rules")]
                                          .filter(function (s) { return s !== "" }).join(" · ")
                                    textFormat: Text.PlainText
                                    color: win.subtle
                                    elide: Text.ElideRight
                                }
                            }
                        }
                        Flow {
                            id: actions
                            // As wide as the buttons in one row.
                            readonly property real rowWidth: {
                                let w = 0, n = 0
                                for (const c of children) if (c.visible) { w += c.implicitWidth; n++ }
                                return w + Math.max(0, n - 1) * spacing
                            }
                            Layout.fillWidth: header.columns === 1
                            Layout.preferredWidth: header.columns === 1 ? -1 : rowWidth
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 8
                            Button {
                                objectName: "equipmentButton"
                                visible: !backend.leveling && win.view === "equipment"
                                text: win.mode === "equipment" ? (qsTr("Bonuses and traits") + win.hint("extras")) : (qsTr("Equipment") + win.hint("equipment"))
                                flat: true
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: win.mode = win.mode === "equipment" ? "extras" : "equipment"
                            }
                            Button {
                                visible: !backend.leveling && (win.view === "equipment" || win.view === "features" || win.view === "spells")
                                text: (qsTr("Character") + win.fixedHint("Esc"))
                                flat: true
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: win.mode = "overview"
                            }
                            Button {
                                objectName: "writeSheetButton"
                                visible: !backend.leveling && win.view === "equipment" && win.hasSheet
                                enabled: backend.loading.indexOf("apply") < 0
                                text: qsTr("Write to the sheet") + win.hint("writeSheet")
                                flat: true
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.writeEquipment()
                            }
                            Button {
                                visible: (win.character.pdf || "") !== ""
                                text: qsTr("Open sheet") + win.hint("openSheet")
                                flat: true
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.openSheet()
                            }
                        }
                    }

                    StackLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        currentIndex: ({ empty: 0, overview: 1, wizard: 2, equipment: 3, builder: 4, features: 5, spells: 6, party: 7, log: 8, settings: 9 })[win.view]

                        // No characters: the ways to start.
                        Welcome { id: welcomeView }

                        Overview { id: overviewPage }

                        Wizard {
                            id: wizard
                        }

                        Equipment {
                            id: equipmentView
                            objectName: "equipmentView"
                            section: win.mode === "extras" ? "extras" : "gear"
                        }

                        Builder {
                            id: builderView
                        }

                        Features {
                            id: featuresView
                            objectName: "featuresView"
                        }

                        Spells {
                            id: spellsView
                            objectName: "spellsView"
                        }

                        Party {
                            id: partyView
                        }

                        Sessions {
                            id: sessionsView
                        }

                        AppSettings {
                            id: settingsView
                        }
                    }

                    // What went wrong, said in the window.
                    Rectangle {
                        objectName: "errorBanner"
                        Layout.fillWidth: true
                        visible: backend.error !== ""
                        implicitHeight: errorRow.implicitHeight + 20
                        radius: Math.min(4, theme.radius)
                        color: Qt.alpha(theme.colors.red, 0.16)
                        border.color: theme.colors.red
                        RowLayout {
                            id: errorRow
                            anchors.fill: parent
                            anchors.margins: 10
                            anchors.leftMargin: 14
                            Label {
                                Layout.fillWidth: true
                                text: backend.error !== "" ? win.errorText(backend.error) : ""
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                            }
                            Button {
                                text: qsTr("Dismiss")
                                flat: true
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.clearError()
                            }
                        }
                    }
                }
            }
        }
    }

    // The wizard's current page, for the window's keys.
    property alias wizardLoader: wizard.loader

    Picture { id: pictureView }

    Menu {
        id: pageMenu
        objectName: "pageMenu"
        Material.roundedScale: theme.radius
        background: Rectangle {
            implicitWidth: 300
            color: win.surface
            border.color: theme.colors.selection
            radius: Math.min(4, theme.radius)
        }
        readonly property bool busy: builder.active || backend.leveling
        readonly property bool someone: backend.current >= 0 && !busy
        MenuItem { text: qsTr("Character") + win.fixedHint("Esc"); enabled: pageMenu.someone; font.bold: win.view === "overview"; onTriggered: win.mode = "overview" }
        MenuItem { text: qsTr("Equipment") + win.hint("equipment"); enabled: pageMenu.someone; font.bold: win.mode === "equipment"; onTriggered: win.mode = "equipment" }
        MenuItem { text: qsTr("Bonuses and traits") + win.hint("extras"); enabled: pageMenu.someone; font.bold: win.mode === "extras"; onTriggered: win.mode = "extras" }
        MenuItem { text: qsTr("Features") + win.hint("features"); enabled: pageMenu.someone; font.bold: win.view === "features"; onTriggered: win.mode = "features" }
        MenuItem { text: qsTr("Spells") + win.hint("spells"); enabled: pageMenu.someone; font.bold: win.view === "spells"; onTriggered: win.mode = "spells" }
        MenuSeparator { }
        MenuItem { text: qsTr("Party") + win.hint("party"); enabled: !pageMenu.busy; font.bold: win.view === "party"; onTriggered: win.mode = "party" }
        MenuItem { text: qsTr("Session log") + win.hint("log"); enabled: !pageMenu.busy; font.bold: win.view === "log"; onTriggered: win.mode = "log" }
        MenuSeparator { }
        MenuItem { text: qsTr("New character") + win.hint("newCharacter"); enabled: !pageMenu.busy; onTriggered: win.newCharacter() }
        MenuItem { text: qsTr("Add from PDF") + win.hint("addFromPdf"); enabled: !pageMenu.busy; onTriggered: backend.addFromPdf() }
        MenuItem { objectName: "shareMenuItem"; text: qsTr("Share this character") + win.hint("share"); enabled: pageMenu.someone && !pageMenu.busy; onTriggered: backend.shareCharacter() }
        MenuItem { objectName: "phoneSyncMenuItem"; text: qsTr("Sync with phone"); enabled: !pageMenu.busy; onTriggered: phoneSync.open() }
        MenuSeparator { }
        MenuItem { text: qsTr("Rules") + win.hint("reference"); onTriggered: rulesReference.open() }
        MenuItem { text: qsTr("Settings") + win.hint("settings"); enabled: !pageMenu.busy; font.bold: win.view === "settings"; onTriggered: win.mode = "settings" }
        MenuItem { text: qsTr("Keyboard shortcuts") + win.hint("help"); onTriggered: help.open() }
        MenuItem { text: qsTr("Quit") + win.hint("quit"); onTriggered: win.tryQuit() }
    }

    RulesReference { id: rulesReference }

    // Syncing with Character Keeper on a phone: listens while this is open, and
    // shows the address and code to type on the phone.
    Popup {
        id: phoneSync
        objectName: "phoneSync"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        width: Math.min(win.width - 48, 520)
        readonly property var sync: backend.phoneSync
        onOpened: sync.start()
        onClosed: sync.stop()
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            width: parent.width
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                text: qsTr("Sync with phone")
                font.bold: true
                font.pixelSize: 20
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                visible: phoneSync.sync.running
                text: qsTr("In Character Keeper on the phone, pull down and choose Sync, then type this computer's address and the code. The phone and this computer need to be on the same network.")
            }
            GridLayout {
                columns: 2
                columnSpacing: 24
                rowSpacing: 8
                visible: phoneSync.sync.running
                Label { text: qsTr("Address") }
                Label {
                    text: phoneSync.sync.addresses.join("  ·  ") || qsTr("No network")
                    font.bold: true
                    font.pixelSize: 20
                    color: theme.accent
                }
                Label { text: qsTr("Code") }
                Label {
                    objectName: "phoneSyncCode"
                    text: phoneSync.sync.code
                    font.bold: true
                    font.pixelSize: 28
                    font.letterSpacing: 4
                    color: theme.accent
                }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: phoneSync.sync.status === "synced" ? theme.accent : theme.foreground
                text: ({
                    waiting: qsTr("Waiting for the phone…"),
                    syncing: qsTr("Syncing…"),
                    synced: qsTr("Synced with the phone at %1. Characters changed there are here now.")
                            .arg(Qt.formatTime(new Date(phoneSync.sync.lastSync), Locale.ShortFormat)),
                    portBusy: qsTr("Port %1 is in use by another program, so the phone can't reach Character Keeper.").arg(phoneSync.sync.port),
                    timedOut: qsTr("Stopped after %1 minutes without the phone. Open this again to sync.").arg(10),
                    tooManyTries: qsTr("Stopped: a wrong code was typed too often. Open this again for a new code.")
                })[phoneSync.sync.status] || ""
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.7
                text: qsTr("If the phone can't reach this computer, a firewall may be in the way: let port %1 in from your home network.").arg(phoneSync.sync.port)
            }
            Button {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Close")
                onClicked: phoneSync.close()
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        GridLayout {
            columns: 2
            rowSpacing: 8
            columnSpacing: 36
            flow: GridLayout.TopToBottom
            // Two columns: half the shortcuts in each.
            rows: Math.ceil(helpRows.count / 2)
            // A popup is not an Item and doesn't inherit the window's
            // mirroring, so its content opts in.
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                id: helpRows
                model: [
                    { keys: "Space", action: qsTr("Level up, then go on to the next step") },
                    { keys: "Esc", action: qsTr("Go back a step, or leave a search field") },
                    { keys: "↑ ↓", action: qsTr("Choose a character, or move through a list") },
                    { keys: "Enter", action: qsTr("Pick what's highlighted in a list") },
                    { keys: "← →", action: qsTr("Lower or raise the highlighted value") },
                    { keys: win.k("hpAverage", "hpRoll"), action: qsTr("Take the average hit points, or roll them") },
                    { keys: win.k("featToggle"), action: qsTr("Switch between ability scores and a feat") },
                    { keys: win.k("search"), action: qsTr("Search the list") },
                    { keys: win.k("openSheet"), action: qsTr("Open the character's sheet") },
                    { keys: win.k("pictures"), action: qsTr("The character's pictures: portrait and full picture") },
                    { keys: win.k("help"), action: qsTr("Show or hide the shortcuts") },
                    { keys: win.k("characters"), action: qsTr("Hide or show the character list") },
                    { keys: win.k("features"), action: qsTr("The character's features, and what they do") },
                    { keys: win.k("filter"), action: qsTr("On the features: show or leave out the hidden ones") },
                    { keys: win.k("spells"), action: qsTr("The character's spells, with their slots") },
                    { keys: win.k("party"), action: qsTr("The party, and the fight in initiative order") },
                    { keys: win.k("log"), action: qsTr("The session log: what happened, session by session") },
                    { keys: win.k("add") + "  Enter  Del", action: qsTr("In the log: write a note, title a session, or remove a line") },
                    { keys: win.k("restore"), action: qsTr("In the log: put back the line just removed") },
                    { keys: win.k("print"), action: qsTr("Make a printable card of the character, or on the spells, a card for each spell") },
                    { keys: win.k("share"), action: qsTr("Share the character as one file, with their pictures and sheet, for someone else's Character Keeper") },
                    { keys: "Space  " + win.k("previousTurn"), action: qsTr("In a fight: the next turn, or back one") },
                    { keys: win.k("add", "rollInitiative"), action: qsTr("In the party: add monsters, or roll the initiative still missing") },
                    { keys: "Enter  " + win.k("hp", "conditions"), action: qsTr("In the party: type the initiative, hit points or conditions of the highlighted one") },
                    { keys: win.k("groupRoll", "concentration"), action: qsTr("In the party: a save or check for everyone, or what the highlighted one concentrates on") },
                    { keys: win.k("reference"), action: qsTr("The rules: conditions, cover, DCs, travel and more") },
                    { keys: "Enter  " + win.k("prepare"), action: qsTr("On the spells: cast the highlighted one, or prepare it") },
                    { keys: win.k("quit"), action: qsTr("Quit") },
                    { keys: win.k("settings"), action: qsTr("Settings: keyboard or mouse, and the keys") },
                    { keys: win.k("newCharacter"), action: qsTr("Make a new character") },
                    { keys: win.k("addFromPdf"), action: qsTr("Add a character from their PDF sheet") },
                    { keys: win.k("hp"), action: qsTr("Hit points: damage, healing, temporary") },
                    { keys: win.k("xp"), action: qsTr("Give XP, or set a milestone level") },
                    { keys: win.k("longRest"), action: qsTr("Long rest: hit points, hit dice and resources back") },
                    { keys: win.k("shortRest"), action: qsTr("Short rest: spend hit dice, and resources come back") },
                    { keys: "1–9", action: qsTr("Use one of a resource, such as Second Wind") },
                    { keys: win.k("deathSave"), action: qsTr("At 0 hit points: roll a death save") },
                    { keys: win.k("conditions"), action: qsTr("Conditions and exhaustion") },
                    { keys: win.k("equipment"), action: qsTr("Equipment, and back") },
                    { keys: win.k("extras"), action: qsTr("Bonuses, feats, proficiencies and traits") },
                    { keys: win.k("add"), action: qsTr("Add to the page: gear, a feat, proficiency or trait, or a feature") },
                    { keys: "Del", action: qsTr("Remove the highlighted item, or hide a sheet's feature") },
                    { keys: win.k("proficient"), action: qsTr("Proficient with the highlighted weapon, or not") },
                    { keys: win.k("attune"), action: qsTr("Attune to the highlighted magic item, or end it") },
                    { keys: "⇧ ← →", action: qsTr("Change coins by 10") },
                    { keys: win.k("writeSheet"), action: qsTr("Write equipment to the sheet") },
                    { keys: win.k("makeSheet"), action: qsTr("Make a fresh printable sheet") },
                    { keys: win.k("guide"), action: qsTr("Open rpgbot.net's guide to the class") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 64
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }

    Dialog {
        id: quitDialog
        objectName: "quitDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: builder.active ? qsTr("Quit without creating the character?") : qsTr("Quit in the middle of a level-up?")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        // Escape keeps going, which loses nothing.
        onRejected: close()
        onAccepted: Qt.quit()

        // A dialog sizes itself to its content's implicit size.
        ColumnLayout {
            implicitWidth: 380
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: builder.active ? qsTr("The character hasn't been saved yet, so the choices made so far will be lost.")
                                     : qsTr("Nothing has been written to the sheet yet, so the choices made so far will be lost.")
            }
        }
        footer: DialogButtonBox {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Button {
                text: qsTr("Keep going")
                flat: true
                Material.roundedScale: theme.radius
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            Button {
                text: qsTr("Quit")
                flat: true
                Material.roundedScale: theme.radius
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
        }
    }
}
