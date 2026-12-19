import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// A new character, step by step: the same keys as a level-up. Space goes on,
// Esc goes back, ↑ ↓ choose, ← → change, Enter picks.
Item {
    id: maker

    property alias loader: stepLoader
    readonly property bool last: builder.step === builder.steps.length - 1
    readonly property var draft: builder.draft
    readonly property var abilities: ["str", "dex", "con", "int", "wis", "cha"]

    ColumnLayout {
        anchors.fill: parent
        spacing: 16

        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: maker.draft.name ? qsTr("New character: %1").arg(maker.draft.name) : qsTr("New character")
                textFormat: Text.PlainText
                font.pixelSize: 28
                font.bold: true
                elide: Text.ElideRight
            }
            Label {
                text: maker.draft.rules === "2014" ? qsTr("2014 rules") : qsTr("2024 rules")
                color: win.subtle
            }
        }

        Flow {
            objectName: "builderSteps"
            Layout.fillWidth: true
            spacing: 6
            Repeater {
                model: builder.steps
                delegate: Rectangle {
                    required property string modelData
                    required property int index
                    implicitWidth: chip.implicitWidth + 20
                    implicitHeight: chip.implicitHeight + 10
                    radius: Math.min(4, theme.radius)
                    color: index === builder.step ? theme.accent : index < builder.step ? theme.colors.selection : "transparent"
                    border.color: index === builder.step ? theme.accent : theme.colors.selection
                    Label {
                        id: chip
                        anchors.centerIn: parent
                        text: (index < builder.step ? "✓ " : "") + win.stepTitle(modelData)
                        font.pixelSize: 12
                        font.bold: index === builder.step
                        color: index === builder.step ? theme.accentForeground : theme.foreground
                    }
                }
            }
        }

        Loader {
            id: stepLoader
            objectName: "builderPage"
            Layout.fillWidth: true
            Layout.fillHeight: true
            // Only while building, or the first step would take the keyboard.
            sourceComponent: !builder.active ? null : ({ basics: basicsStep, species: listStep, background: listStep, abilities: scoresStep,
                                bonuses: bonusStep, skills: skillsStep, style: styleStep, equipment: kitStep, spells: spellsStep,
                                review: reviewStep })[builder.stepName] || null
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Button {
                objectName: "builderBack"
                text: builder.step === 0 ? qsTr("Cancel") : qsTr("Back")
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: builder.back()
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                text: backend.loading.indexOf("builder-plan") >= 0 || backend.loading.indexOf("builder-spells") >= 0
                      ? qsTr("Reading the class from the wiki…") : ""
                color: win.subtle
                elide: Text.ElideRight
            }
            Button {
                id: goOn
                objectName: "builderNext"
                text: maker.last ? qsTr("Create %1").arg(maker.draft.name || "") : qsTr("Next")
                highlighted: true
                enabled: builder.canGoOn
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: builder.next()
                contentItem: Label {
                    text: goOn.text
                    textFormat: Text.PlainText
                    font: goOn.font
                    color: goOn.enabled ? theme.accentForeground : win.subtle
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }

    // A row in a list to pick from.
    component Choice: Rectangle {
        id: choice
        property string title
        property string detail
        property bool current: false
        property bool chosen: false
        property bool locked: false
        signal picked()
        implicitHeight: choiceRow.implicitHeight + 14
        radius: Math.min(4, theme.radius)
        color: current ? theme.colors.selection : "transparent"
        RowLayout {
            id: choiceRow
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 10
            Label {
                text: choice.chosen ? "✓" : ""
                Layout.preferredWidth: 14
                color: theme.accent
                font.bold: true
            }
            Label {
                Layout.fillWidth: true
                text: choice.title
                textFormat: Text.PlainText
                font.bold: choice.chosen
                color: choice.locked ? win.subtle : theme.foreground
                elide: Text.ElideRight
            }
            Label {
                text: choice.detail
                textFormat: Text.PlainText
                color: win.subtle
                font.pixelSize: 12
            }
        }
        TapHandler { onTapped: choice.picked() }
    }

    // ---------------------------------------------------------------- basics
    Component {
        id: basicsStep
        RowLayout {
            id: basics
            spacing: 24
            property int highlighted: Math.max(0, builder.classes.findIndex(function (c) { return c.name === maker.draft.className }))
            function move(d) { highlighted = Math.max(0, Math.min(builder.classes.length - 1, highlighted + d)); classList.positionViewAtIndex(highlighted, ListView.Contain) }
            function choose() { builder.set("className", builder.classes[highlighted].name) }
            function adjust(d) { builder.set("rules", d > 0 ? "2024" : "2014") }
            function focusSearch() { nameField.forceActiveFocus() }
            Component.onCompleted: if (!maker.draft.name) nameField.forceActiveFocus()

            ColumnLayout {
                // A layout fills by default; this one keeps its width so the
                // class list beside it gets the rest.
                Layout.fillWidth: false
                Layout.preferredWidth: 360
                Layout.fillHeight: true
                spacing: 12
                TextField {
                    id: nameField
                    objectName: "builderName"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Name")
                    Component.onCompleted: text = maker.draft.name || ""
                    Material.roundedScale: theme.radius
                    onTextEdited: builder.set("name", text)
                    onAccepted: listPane.forceActiveFocus()
                }
                TextField {
                    Layout.fillWidth: true
                    placeholderText: qsTr("Alignment (optional)")
                    Component.onCompleted: text = maker.draft.alignment || ""
                    Material.roundedScale: theme.radius
                    onTextEdited: builder.set("alignment", text)
                    onAccepted: listPane.forceActiveFocus()
                }
                Label { text: qsTr("Rules"); font.bold: true; Layout.topMargin: 6 }
                RowLayout {
                    spacing: 6
                    Pill { text: qsTr("2014"); on: maker.draft.rules === "2014"; onClicked: builder.set("rules", "2014") }
                    Pill { text: qsTr("2024"); on: maker.draft.rules === "2024"; onClicked: builder.set("rules", "2024") }
                }
                Label { text: qsTr("Levelling"); font.bold: true; Layout.topMargin: 6 }
                RowLayout {
                    spacing: 6
                    Pill { text: qsTr("Milestones"); on: maker.draft.milestone === true; onClicked: builder.set("milestone", true) }
                    Pill { text: qsTr("Experience points"); on: maker.draft.milestone === false; onClicked: builder.set("milestone", false) }
                }
                Label { text: qsTr("Starting level"); font.bold: true; Layout.topMargin: 6 }
                RowLayout {
                    spacing: 6
                    Pill { text: "−"; on: false; enabled: (maker.draft.startLevel || 1) > 1; onClicked: builder.set("startLevel", (maker.draft.startLevel || 1) - 1) }
                    Label {
                        objectName: "startLevel"
                        text: String(maker.draft.startLevel || 1)
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        Layout.preferredWidth: 28
                    }
                    Pill { text: "+"; on: false; enabled: (maker.draft.startLevel || 1) < 20; onClicked: builder.set("startLevel", (maker.draft.startLevel || 1) + 1) }
                }
                Label {
                    Layout.fillWidth: true
                    visible: (maker.draft.startLevel || 1) > 1
                    wrapMode: Text.Wrap
                    color: win.subtle
                    font.pixelSize: 12
                    text: qsTr("Made at level 1, then levelled up one level at a time, where each level's class can be another: that's multiclassing.")
                }
                Label {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    wrapMode: Text.Wrap
                    color: win.subtle
                    font.pixelSize: 12
                    text: qsTr("Type a name, press Enter, then pick a class with ↑ ↓ and Enter. ← → switch the rules, + − the starting level.")
                }
                Item { Layout.fillHeight: true }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 6
                Label { text: qsTr("Class"); font.bold: true }
                ListView {
                    id: classList
                    objectName: "classList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 2
                    model: builder.classes
                    delegate: Choice {
                        required property var modelData
                        required property int index
                        width: ListView.view.width
                        title: win.className(modelData.name)
                        detail: qsTr("d%1 hit die").arg(modelData.hitDie)
                              + (modelData.spellcasting ? " · " + qsTr("casts with %1").arg(win.abilityShort(modelData.spellcasting)) : "")
                        current: index === basics.highlighted
                        chosen: maker.draft.className === modelData.name
                        onPicked: { basics.highlighted = index; builder.set("className", modelData.name) }
                    }
                }
                Label {
                    Layout.fillWidth: true
                    // Blood Hunters and Mystics have no guide: no link.
                    visible: !!maker.draft.className && !!(builder.classes.find(function (c) { return c.name === maker.draft.className }) || {}).guide
                    text: "<a href=\"guide\">" + qsTr("Read rpgbot.net's guide to the %1").arg(win.className(maker.draft.className)) + "</a>"
                    textFormat: Text.StyledText
                    linkColor: theme.accent
                    font.pixelSize: 12
                    onLinkActivated: Qt.openUrlExternally(builder.classes.find(function (c) { return c.name === maker.draft.className }).guide)
                }
            }
        }
    }

    // ---------------------------------------------------------------- species and background
    Component {
        id: listStep
        RowLayout {
            id: pick
            spacing: 24
            readonly property bool isSpecies: builder.stepName === "species"
            readonly property string key: isSpecies ? "species" : "background"
            // The wikis' and Open5e's, fetched once this step is first shown.
            readonly property var catalog: backend.catalogs[key + "-" + (maker.draft.rules === "2014" ? "2014" : "2024")] || []
            readonly property bool fetching: backend.loading.indexOf("catalog-" + key + "-" + (maker.draft.rules === "2014" ? "2014" : "2024")) >= 0
            property string query: ""
            // The rules' own first, then the sources', then one's own.
            readonly property var options: {
                const q = query.trim().toLowerCase()
                const match = function (n) { return q === "" || String(n).toLowerCase().indexOf(q) >= 0 }
                const out = (isSpecies ? builder.species : builder.backgrounds).filter(function (o) { return match(o.name) })
                for (const e of catalog)
                    if (match(e.name)) out.push({ name: e.name, catalog: true, entry: e })
                out.push({ name: "custom" })
                return out
            }
            readonly property var shown: options[highlighted] || ({})
            // What a wiki or Open5e said about the one picked or typed.
            readonly property var wiki: maker.draft[key + "Wiki"] || null
            readonly property string lookupState: builder.lookups[key] || ""
            // Whether the highlighted row is the one that was read.
            readonly property bool showsWiki: wiki !== null && (shown.catalog ? isChosen(shown)
                                                                              : shown.name === "custom" && !maker.draft[key + "Ref"])
            readonly property var facts: showsWiki ? wiki : shown
            property int highlighted: 0
            function isChosen(o) {
                return o.catalog ? maker.draft[key] === "custom" && maker.draft[key + "Ref"] === o.entry.from + ":" + o.entry.ref
                                 : o.name === "custom" ? maker.draft[key] === "custom" && !maker.draft[key + "Ref"]
                                                       : maker.draft[key] === o.name
            }
            function reset() {
                query = ""
                searchField.text = ""
                highlighted = Math.max(0, options.findIndex(isChosen))
                ownName.text = maker.draft[key + "Ref"] ? "" : (maker.draft[isSpecies ? "speciesName" : "backgroundName"] || "")
                optionList.positionViewAtIndex(highlighted, ListView.Contain)
                backend.loadCatalog(key, maker.draft.rules === "2014" ? "2014" : "2024")
            }
            // After the page's other bindings have followed the step.
            onIsSpeciesChanged: Qt.callLater(reset)
            Component.onCompleted: reset()
            function move(d) { highlighted = Math.max(0, Math.min(options.length - 1, highlighted + d)); optionList.positionViewAtIndex(highlighted, ListView.Contain) }
            function choose() {
                const o = options[highlighted]
                if (!o) return
                if (o.catalog) {
                    builder.pickEntry(key, o.entry)
                    return
                }
                builder.set(key, o.name)
                if (o.name === "custom") ownName.forceActiveFocus()
            }
            function focusSearch() { searchField.forceActiveFocus() }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 6
                Label {
                    text: pick.isSpecies ? qsTr("Species") : qsTr("Background")
                    font.pixelSize: 20
                    font.bold: true
                }
                TextField {
                    id: searchField
                    objectName: "builderSearch"
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    placeholderText: pick.fetching ? qsTr("Search (/) · fetching the wikis' and Open5e's lists…")
                                     : pick.catalog.length > 0 ? qsTr("Search %Ln more from the wikis and Open5e (/)", "", pick.catalog.length)
                                     : qsTr("Search (/)")
                    Material.roundedScale: theme.radius
                    onTextEdited: { pick.query = text; pick.highlighted = 0; optionList.positionViewAtIndex(0, ListView.Beginning) }
                    // Enter picks the highlighted match; ↑ ↓ move while typing.
                    onAccepted: { pick.choose(); listPane.forceActiveFocus() }
                }
                ListView {
                    id: optionList
                    objectName: "optionList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 2
                    model: pick.options
                    delegate: Choice {
                        required property var modelData
                        required property int index
                        width: ListView.view.width
                        title: modelData.name === "custom" ? (pick.isSpecies ? qsTr("Another species…") : qsTr("Another background…")) : modelData.name
                        detail: modelData.catalog ? win.sourceName(modelData.entry) : ""
                        current: index === pick.highlighted
                        chosen: pick.isChosen(modelData)
                        onPicked: { pick.highlighted = index; pick.choose() }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    // Room for the field's label, which floats above it.
                    Layout.topMargin: 10
                    visible: maker.draft[pick.key] === "custom"
                    spacing: 8
                    TextField {
                        id: ownName
                        Layout.fillWidth: true
                        placeholderText: pick.isSpecies ? qsTr("Its name, like Giff") : qsTr("Its name, like Haunted One")
                        Material.roundedScale: theme.radius
                        onTextEdited: builder.set(pick.isSpecies ? "speciesName" : "backgroundName", text)
                        // Enter looks it up; the list has the keys again after.
                        onAccepted: {
                            builder.lookup(pick.key)
                            listPane.forceActiveFocus()
                        }
                    }
                    Button {
                        text: pick.lookupState === "searching" ? qsTr("Looking…") : qsTr("Look it up")
                        enabled: ownName.text.trim() !== "" && pick.lookupState !== "searching"
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: builder.lookup(pick.key)
                    }
                }
            }

            // What the highlighted one brings.
            Rectangle {
                Layout.preferredWidth: 300
                Layout.fillHeight: true
                radius: theme.radius
                color: win.surface
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 8
                    Label {
                        Layout.fillWidth: true
                        text: pick.shown.name === "custom" ? (pick.showsWiki ? pick.wiki.name : qsTr("Your own")) : (pick.facts.name || "")
                        textFormat: Text.PlainText
                        font.pixelSize: 18
                        font.bold: true
                        wrapMode: Text.Wrap
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: win.subtle
                        textFormat: Text.PlainText
                        text: {
                            const s = pick.facts
                            if (s.catalog) {
                                const chosen = pick.isChosen(s)
                                if (chosen && pick.lookupState === "searching") return qsTr("Reading it…")
                                if (chosen && pick.lookupState === "offline") return qsTr("%1 couldn't be reached. Try again later, or make it your own.").arg(win.sourceName(s.entry))
                                if (chosen && pick.lookupState === "missing") return qsTr("Its page couldn't be read. Pick another, or make it your own with its name.")
                                return qsTr("From %1. Enter reads what it brings.").arg(win.sourceName(s.entry))
                            }
                            if (s.name === "custom" && pick.lookupState === "missing")
                                return (win.mouseMode ? qsTr("Not on the D&D 5e Wiki by that name. It can still be your own: once the character is made, Bonuses and traits adds its traits, proficiencies and bonuses.") : qsTr("Not on the D&D 5e Wiki by that name. It can still be your own: once the character is made, %1 adds its traits, proficiencies and bonuses.").arg(win.k("extras")))
                            if (s.name === "custom" && pick.lookupState === "offline")
                                return (win.mouseMode ? qsTr("The D&D 5e Wiki couldn't be reached. It can still be your own, with its traits added under Bonuses and traits later.") : qsTr("The D&D 5e Wiki couldn't be reached. It can still be your own, with its traits added with %1 later.").arg(win.k("extras")))
                            if (s.name === "custom")
                                return pick.isSpecies
                                    ? (win.mouseMode ? qsTr("Any species from another book or your table. Type its name and press Enter to look it up on the D&D 5e Wiki, or keep it your own and add its traits under Bonuses and traits once the character is made.") : qsTr("Any species from another book or your table. Type its name and press Enter to look it up on the D&D 5e Wiki, or keep it your own and add its traits with %1 once the character is made.").arg(win.k("extras")))
                                    : (win.mouseMode ? qsTr("Any background. Type its name and press Enter to look it up on the D&D 5e Wiki, or keep it your own: pick two skills in the skills step, and add its tools and languages under Bonuses and traits.") : qsTr("Any background. Type its name and press Enter to look it up on the D&D 5e Wiki, or keep it your own: pick two skills in the skills step, and add its tools and languages with %1.").arg(win.k("extras")))
                            const lines = []
                            if (pick.isSpecies) {
                                lines.push(qsTr("Speed %1 ft., %2").arg(s.speed).arg(s.size === "Small" ? qsTr("Small") : s.size === "Large" ? qsTr("Large") : qsTr("Medium")))
                                const b = Object.keys(s.bonus || {}).map(function (a) { return win.signed(s.bonus[a]) + " " + win.abilityShort(a) })
                                if (b.length) lines.push(b.join(", "))
                                else if (s.flexible && maker.draft.rules === "2014") lines.push(qsTr("+2 and +1, or +1 to three, where you like"))
                                if ((s.speeds || []).length) lines.push(s.speeds.map(function (v) { return qsTr("%1 ft. %2").arg(v.split(" ")[1]).arg(v.split(" ")[0]) }).join(", "))
                                if ((s.weapons || []).length || (s.armor || []).length)
                                    lines.push(qsTr("Trained with: %1").arg((s.armor || []).map(function (a) { return a + " armor" }).concat(s.weapons || []).join(", ")))
                            } else {
                                lines.push((s.skills || []).length ? qsTr("Skills: %1").arg((s.skills || []).map(win.skillName).join(", "))
                                                                   : qsTr("Skills: two of your choice, in the skills step"))
                                if (s.tool) lines.push(qsTr("Tools: %1").arg(s.tool))
                                if (s.languages) lines.push(qsTr("Languages: %1").arg(s.languages))
                                if ((s.kit || []).length) lines.push(qsTr("Belongings: %1").arg(s.kit.join(", ")))
                                if (s.abilities) lines.push(qsTr("Increases: %1").arg(s.abilities.map(win.abilityShort).join(", ")))
                                if (s.feat) lines.push(qsTr("Origin feat: %1").arg(s.feat))
                            }
                            return lines.join("\n")
                        }
                    }
                    Label {
                        readonly property var traits: pick.facts.traits || []
                        Layout.fillWidth: true
                        visible: pick.isSpecies && traits.length > 0
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: traits.join(" · ")
                    }
                    Label {
                        Layout.fillWidth: true
                        readonly property string url: pick.showsWiki ? String(pick.wiki.url || "") : ""
                        readonly property bool fandom: url.startsWith("https://dnd-5e.fandom.com/")
                        visible: fandom || url.startsWith("https://dnd2024.wikidot.com/")
                        text: "<a href=\"wiki\">" + (fandom ? qsTr("Read it on the D&D 5e Wiki") : qsTr("Read it on dnd2024.wikidot.com")) + "</a>"
                        textFormat: Text.StyledText
                        linkColor: theme.accent
                        font.pixelSize: 12
                        onLinkActivated: if (visible) Qt.openUrlExternally(url)
                    }
                    Item { Layout.fillHeight: true }
                }
            }
        }
    }

    // ---------------------------------------------------------------- ability scores
    Component {
        id: scoresStep
        ColumnLayout {
            id: scores
            spacing: 12
            property int highlighted: 0
            function move(d) { highlighted = Math.max(0, Math.min(5, highlighted + d)) }
            function adjust(d) { builder.changeScore(maker.abilities[highlighted], d) }
            function roll() { builder.roll() }
            function choose() { }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Ability scores")
                    font.pixelSize: 20
                    font.bold: true
                }
                Pill { objectName: "methodArray"; text: qsTr("Standard array"); on: maker.draft.method === "array"; onClicked: builder.set("method", "array") }
                Pill { objectName: "methodPoints"; text: qsTr("Point buy"); on: maker.draft.method === "pointbuy"; onClicked: builder.set("method", "pointbuy") }
                Pill {
                    objectName: "methodRoll"
                    text: (qsTr("Roll 4d6") + win.hint("rollAbilities"))
                    on: maker.draft.method === "roll"
                    onClicked: (maker.draft.rolled || []).length === 6 ? builder.set("method", "roll") : builder.roll()
                }
                Pill { objectName: "methodManual"; text: qsTr("Your own rolls"); on: maker.draft.method === "manual"; onClicked: builder.set("method", "manual") }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: win.subtle
                text: maker.draft.method === "pointbuy"
                      ? qsTr("27 points to spend on scores from 8 to 15. %Ln points left.", "", builder.pointsLeft)
                      : maker.draft.method === "manual"
                        ? (win.mouseMode ? qsTr("Rolled with your own dice? Type each score in (3 to 18), or set it with ‹ ›.")
                                         : qsTr("Rolled with your own dice? Type each score in (3 to 18), or set the highlighted one with ← →."))
                      : maker.draft.method === "roll" && (maker.draft.rolled || []).length === 6
                        ? (win.mouseMode ? qsTr("Rolled %1. ‹ › move each number to where you want it.") : qsTr("Rolled %1. ← → move each number to where you want it.")).arg(maker.draft.rolled.join(", "))
                          + " " + (builder.rollsLeft > 1 ? qsTr("Rolling again replaces these for good: %1 rolls left.").arg(builder.rollsLeft)
                                   : builder.rollsLeft === 1 ? qsTr("Rolling again replaces these for good: one roll left.")
                                   : qsTr("That was the last roll: these stand."))
                        : maker.draft.method === "roll"
                          ? (win.mouseMode ? qsTr("Roll 4d6 rolls six times, keeping the highest three each time.") : qsTr("Press %1 to roll 4d6 six times, keeping the highest three each time.").arg(win.k("rollAbilities")))
                            + " " + qsTr("You can roll up to three times; each roll replaces the one before.")
                          : win.mouseMode ? qsTr("15, 14, 13, 12, 10 and 8, one to each. ‹ › trade the highlighted score with its neighbour.")
                          : qsTr("15, 14, 13, 12, 10 and 8, one to each. ← → trade the highlighted score with its neighbour.")
            }
            Button {
                objectName: "rollAgain"
                visible: maker.draft.method === "roll" && (maker.draft.rolled || []).length === 6 && builder.rollsLeft > 0
                text: qsTr("Roll again") + win.hint("rollAbilities")
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: builder.roll()
            }
            Repeater {
                model: maker.abilities
                delegate: Rectangle {
                    id: abilityRow
                    required property string modelData
                    required property int index
                    readonly property var s: builder.scores[modelData] || ({})
                    Layout.fillWidth: true
                    implicitHeight: 44
                    radius: Math.min(4, theme.radius)
                    color: index === scores.highlighted ? theme.colors.selection : "transparent"
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        spacing: 16
                        Label { Layout.fillWidth: true; text: win.abilityName(abilityRow.modelData); font.bold: true }
                        Label {
                            text: "‹"; visible: abilityRow.index === scores.highlighted; color: theme.accent; font.pixelSize: 18
                            leftPadding: 8; rightPadding: 8
                            TapHandler { onTapped: builder.changeScore(abilityRow.modelData, -1) }
                        }
                        Label {
                            visible: maker.draft.method !== "manual"
                            Layout.preferredWidth: 30; horizontalAlignment: Text.AlignHCenter; text: String(abilityRow.s.base); font.pixelSize: 18
                        }
                        // Scores from the table's own dice are typed in.
                        TextField {
                            objectName: "typedScore_" + abilityRow.modelData
                            visible: maker.draft.method === "manual"
                            Layout.preferredWidth: 56
                            horizontalAlignment: Text.AlignHCenter
                            font.pixelSize: 18
                            validator: IntValidator { bottom: 0; top: 99 }
                            Material.roundedScale: theme.radius
                            text: String(abilityRow.s.base)
                            onActiveFocusChanged: if (activeFocus) scores.highlighted = abilityRow.index
                            onAccepted: listPane.forceActiveFocus()
                            onEditingFinished: {
                                if (text !== "") builder.setScore(abilityRow.modelData, text)
                                // Show what was kept (3 to 18).
                                text = Qt.binding(function () { return String(abilityRow.s.base) })
                            }
                        }
                        Label {
                            text: "›"; visible: abilityRow.index === scores.highlighted; color: theme.accent; font.pixelSize: 18
                            leftPadding: 8; rightPadding: 8
                            TapHandler { onTapped: builder.changeScore(abilityRow.modelData, 1) }
                        }
                        Label { Layout.preferredWidth: 40; text: abilityRow.s.bonus ? win.signed(abilityRow.s.bonus) : ""; color: theme.accent }
                        Label { Layout.preferredWidth: 34; text: String(abilityRow.s.score); font.pixelSize: 20; font.bold: true }
                        Label { Layout.preferredWidth: 34; text: win.signed(abilityRow.s.mod || 0); color: win.subtle }
                    }
                    TapHandler { onTapped: scores.highlighted = abilityRow.index }
                }
            }
            Item { Layout.fillHeight: true }
        }
    }

    // ---------------------------------------------------------------- increases
    Component {
        id: bonusStep
        ColumnLayout {
            id: bonuses
            spacing: 12
            readonly property var rule: builder.bonusRule
            readonly property var allowed: rule.allowed || []
            property int highlighted: 0
            function move(d) { highlighted = Math.max(0, Math.min(allowed.length - 1, highlighted + d)) }
            function adjust(d) { builder.changeBonus(allowed[highlighted], d) }
            function choose() { }
            Label { text: qsTr("Ability increases"); font.pixelSize: 20; font.bold: true }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: win.subtle
                text: (rule.patterns || []).length === 1
                      ? qsTr("Your species adds 1 to two scores of your choice.")
                      : maker.draft.rules === "2024"
                        ? qsTr("Your background raises one of these by 2 and another by 1, or all three by 1.")
                        : qsTr("Raise one score by 2 and another by 1, or three scores by 1.")
            }
            Repeater {
                model: bonuses.allowed
                delegate: Rectangle {
                    id: bonusRow
                    required property string modelData
                    required property int index
                    readonly property int bonus: (bonuses.rule.chosen || {})[modelData] || 0
                    Layout.fillWidth: true
                    implicitHeight: 44
                    radius: Math.min(4, theme.radius)
                    color: index === bonuses.highlighted ? theme.colors.selection : "transparent"
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        spacing: 16
                        Label { Layout.fillWidth: true; text: win.abilityName(bonusRow.modelData); font.bold: true }
                        Label { text: "‹"; visible: bonusRow.index === bonuses.highlighted; color: theme.accent; font.pixelSize: 18 }
                        Label { Layout.preferredWidth: 30; horizontalAlignment: Text.AlignHCenter; text: bonusRow.bonus ? win.signed(bonusRow.bonus) : "—"; font.pixelSize: 18; color: bonusRow.bonus ? theme.accent : win.subtle }
                        Label { text: "›"; visible: bonusRow.index === bonuses.highlighted; color: theme.accent; font.pixelSize: 18 }
                        Label { Layout.preferredWidth: 34; text: String((builder.scores[bonusRow.modelData] || {}).score); font.pixelSize: 20; font.bold: true }
                    }
                    TapHandler { onTapped: bonuses.highlighted = bonusRow.index }
                }
            }
            Item { Layout.fillHeight: true }
        }
    }

    // ---------------------------------------------------------------- skills
    Component {
        id: skillsStep
        ColumnLayout {
            id: skills
            spacing: 10
            readonly property var rule: builder.skillRule
            readonly property var entries: {
                const out = []
                for (const s of rule.fixed || []) out.push({ key: s, locked: true })
                const pickable = (rule.classList || []).concat((rule.extraList || []).filter(function (s) { return (rule.classList || []).indexOf(s) < 0 }))
                for (const s of pickable) out.push({ key: s, locked: false, extra: (rule.classList || []).indexOf(s) < 0 })
                return out
            }
            property int highlighted: (rule.fixed || []).length
            function move(d) { highlighted = Math.max(0, Math.min(entries.length - 1, highlighted + d)); skillList.positionViewAtIndex(highlighted, ListView.Contain) }
            function choose() { const e = entries[highlighted]; if (e && !e.locked) builder.toggleSkill(e.key) }
            Label { text: qsTr("Skills"); font.pixelSize: 20; font.bold: true }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: win.subtle
                text: qsTr("%1 from the class's list").arg(rule.classCount || 0)
                      + ((rule.extraCount || 0) > 0 ? ", " + qsTr("%1 more from your species or background").arg(rule.extraCount) : "")
                      + ". " + qsTr("%Ln chosen", "", (rule.chosen || []).length)
            }
            ListView {
                id: skillList
                objectName: "skillList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2
                model: skills.entries
                delegate: Choice {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    title: win.skillName(modelData.key)
                    detail: modelData.locked ? qsTr("From your background or species")
                                             : modelData.extra ? qsTr("Species or background pick") : ""
                    locked: modelData.locked
                    current: index === skills.highlighted
                    chosen: modelData.locked || (skills.rule.chosen || []).indexOf(modelData.key) >= 0
                    onPicked: { skills.highlighted = index; skills.choose() }
                }
            }
        }
    }

    // ---------------------------------------------------------------- fighting style
    Component {
        id: styleStep
        ColumnLayout {
            id: stylePage
            spacing: 10
            readonly property var names: builder.styleChoices()
            readonly property var rules: backend.catalog.styles || []
            property int highlighted: Math.max(0, names.indexOf(String(maker.draft.style || "")))
            function textOf(name) {
                const s = rules.find(function (r) { return r.name === name }) || {}
                return maker.draft.rules === "2024" && s.text2024 ? s.text2024 : (s.text || "")
            }
            function move(d) { highlighted = Math.max(0, Math.min(names.length - 1, highlighted + d)); styleList.positionViewAtIndex(highlighted, ListView.Contain) }
            function choose() { if (names[highlighted]) builder.set("style", names[highlighted]) }
            Label { text: qsTr("Fighting style"); font.pixelSize: 20; font.bold: true }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: win.subtle
                text: qsTr("A Fighter has one from level 1. It counts in the attacks and Armor Class, and can be changed later under Equipment.")
            }
            ListView {
                id: styleList
                objectName: "styleList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2
                model: stylePage.names
                delegate: Choice {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    title: modelData
                    current: index === stylePage.highlighted
                    chosen: maker.draft.style === modelData
                    onPicked: { stylePage.highlighted = index; stylePage.choose() }
                }
            }
            // What the highlighted one does.
            Label {
                objectName: "styleText"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: stylePage.textOf(stylePage.names[stylePage.highlighted] || "")
            }
        }
    }

    // ---------------------------------------------------------------- starting equipment
    Component {
        id: kitStep
        ColumnLayout {
            id: kitPage
            spacing: 14
            // Classes are keyed by the first word of their name ("blood" for Blood Hunter).
            readonly property var cls: (backend.catalog.classes || {})[(String(maker.draft.className).toLowerCase().match(/[a-z]+/) || [""])[0]] || ({})
            readonly property var bg: maker.draft.background === "custom" ? (maker.draft.backgroundWiki || ({}))
                                      : (((backend.catalog.backgrounds || {})[maker.draft.rules] || [])
                                         .find(function (b) { return b.name === maker.draft.background })) || ({})
            readonly property bool bgHasKit: (bg.kit || []).length > 0
            readonly property int bgGold: maker.draft.rules === "2024" ? 50 : 10
            // ↑ ↓ move between the class's choice and the background's.
            property int row: 0
            function counted(names) {
                const counts = {}
                for (const name of names || []) counts[name] = (counts[name] || 0) + 1
                return Object.keys(counts).map(function (n) { return counts[n] > 1 ? n + " ×" + counts[n] : n }).join(", ")
            }
            function move(d) { if (bgHasKit) row = d > 0 ? 1 : 0 }
            function adjust(d) { builder.set(row === 1 ? "bgKit" : "kit", d > 0 ? "gold" : "kit") }
            function choose() {
                const key = row === 1 ? "bgKit" : "kit"
                builder.set(key, maker.draft[key] === "kit" ? "gold" : "kit")
            }
            Label { text: qsTr("Starting equipment"); font.pixelSize: 20; font.bold: true }
            Label {
                text: win.className(maker.draft.className)
                font.bold: true
                color: kitPage.row === 0 && kitPage.bgHasKit ? theme.accent : win.subtle
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 16
                ChoiceCard {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    value: qsTr("The kit")
                    caption: qsTr("Plus %1 gp").arg(kitPage.cls.kitGold || 0)
                    detail: kitPage.counted(kitPage.cls.kit)
                    chosen: maker.draft.kit === "kit"
                    onPicked: { kitPage.row = 0; builder.set("kit", "kit") }
                }
                ChoiceCard {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    value: qsTr("%1 gp").arg(kitPage.cls.startingGold || 0)
                    caption: qsTr("Gold to buy your own")
                    detail: qsTr("Add what you buy on the Equipment page.")
                    chosen: maker.draft.kit === "gold"
                    onPicked: { kitPage.row = 0; builder.set("kit", "gold") }
                }
            }
            Label {
                visible: kitPage.bgHasKit
                Layout.topMargin: 6
                text: kitPage.bg.name || maker.draft.background || ""
                textFormat: Text.PlainText
                font.bold: true
                color: kitPage.row === 1 ? theme.accent : win.subtle
            }
            RowLayout {
                visible: kitPage.bgHasKit
                Layout.fillWidth: true
                spacing: 16
                ChoiceCard {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    value: qsTr("Its belongings")
                    caption: qsTr("Plus %1 gp").arg(kitPage.bg.kitGold || 0)
                    detail: kitPage.counted(kitPage.bg.kit)
                    chosen: maker.draft.bgKit !== "gold"
                    onPicked: { kitPage.row = 1; builder.set("bgKit", "kit") }
                }
                ChoiceCard {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    value: qsTr("%1 gp").arg(kitPage.bgGold)
                    caption: qsTr("Gold to buy your own")
                    detail: ""
                    chosen: maker.draft.bgKit === "gold"
                    onPicked: { kitPage.row = 1; builder.set("bgKit", "gold") }
                }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: win.subtle
                text: kitPage.bgHasKit
                      ? qsTr("↑ ↓ switch between the class and the background, ← → choose.")
                      : maker.draft.rules === "2024"
                        ? qsTr("Your background adds 50 gp; add its belongings on the Equipment page if you'd rather have them. The kit follows the 2024 Player's Handbook.")
                        : qsTr("Your background adds 10 gp; add its other belongings on the Equipment page. The kit follows the 2024 Player's Handbook.")
            }
            Item { Layout.fillHeight: true }
        }
    }

    // ---------------------------------------------------------------- spells
    Component {
        id: spellsStep
        ColumnLayout {
            id: spellsPage
            spacing: 10
            readonly property var chosen: (maker.draft.spells || []).map(function (s) { return s.name })
            readonly property var shown: builder.spells.filter(function (s) {
                const q = search.text.trim().toLowerCase()
                return s.level <= Math.max(1, builder.plan.spellMax || 0) && (q === "" || s.name.toLowerCase().indexOf(q) >= 0)
            })
            function move(d) { spellList.currentIndex = Math.max(0, Math.min(spellList.count - 1, spellList.currentIndex + d)) }
            function choose() { if (shown[spellList.currentIndex]) builder.toggleSpell(shown[spellList.currentIndex]) }
            function focusSearch() { search.forceActiveFocus() }
            Label { text: qsTr("Spells"); font.pixelSize: 20; font.bold: true }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: win.subtle
                text: ((builder.plan.reminders || []).filter(function (r) { return r.kind === "spells" })
                       .map(function (r) { return r.name + ": " + r.to }).join("   ·   ") || qsTr("Your class's cantrips and 1st-level spells."))
                      + "   ·   " + qsTr("%Ln chosen", "", spellsPage.chosen.length)
            }
            TextField {
                id: search
                Layout.fillWidth: true
                placeholderText: (qsTr("Search spells") + win.hint("search"))
                Material.roundedScale: theme.radius
                onTextChanged: spellList.currentIndex = 0
                onAccepted: listPane.forceActiveFocus()
            }
            ListView {
                id: spellList
                objectName: "builderSpells"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2
                model: spellsPage.shown
                delegate: Choice {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    title: modelData.name
                    detail: (modelData.level === 0 ? qsTr("Cantrip") : qsTr("Level %1").arg(modelData.level)) + (modelData.school ? " · " + modelData.school : "")
                    current: index === spellList.currentIndex
                    chosen: spellsPage.chosen.indexOf(modelData.name) >= 0
                    onPicked: { spellList.currentIndex = index; spellsPage.choose() }
                }
            }
        }
    }

    // ---------------------------------------------------------------- review
    Component {
        id: reviewStep
        Flickable {
            id: reviewPage
            contentHeight: review.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            readonly property var p: builder.preview
            function move(d) { contentY = Math.max(0, Math.min(contentHeight - height, contentY + d * 40)) }
            ColumnLayout {
                id: review
                width: parent.width
                spacing: 14
                Label {
                    Layout.fillWidth: true
                    text: qsTr("%1, level 1 %2").arg(maker.draft.name).arg(win.className(maker.draft.className))
                    textFormat: Text.PlainText
                    font.pixelSize: 20
                    font.bold: true
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    color: win.subtle
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: [reviewPage.p.race, reviewPage.p.background, maker.draft.alignment].filter(function (s) { return s }).join(" · ")
                }
                RowLayout {
                    spacing: 28
                    Repeater {
                        model: [{ v: builder.hp, l: qsTr("Hit points") }, { v: (reviewPage.p || {}).ac, l: qsTr("Armor Class") },
                                { v: win.signed((reviewPage.p || {}).initiative || 0), l: qsTr("Initiative") },
                                { v: (reviewPage.p || {}).speed, l: qsTr("Speed") }]
                        delegate: ColumnLayout {
                            required property var modelData
                            spacing: 0
                            Label { text: String(modelData.v); font.pixelSize: 24; font.bold: true; textFormat: Text.PlainText }
                            Label { text: modelData.l; color: win.subtle; font.pixelSize: 12 }
                        }
                    }
                }
                RowLayout {
                    spacing: 18
                    Repeater {
                        model: maker.abilities
                        delegate: ColumnLayout {
                            required property string modelData
                            spacing: 0
                            Label { text: win.abilityShort(modelData); color: win.subtle; font.pixelSize: 12 }
                            Label { text: String((builder.scores[modelData] || {}).score); font.pixelSize: 20; font.bold: true }
                            Label { text: win.signed((builder.scores[modelData] || {}).mod || 0); color: win.subtle }
                        }
                    }
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 20
                    rowSpacing: 8
                    Label { text: qsTr("Skills"); color: win.subtle }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: Object.keys((reviewPage.p || {}).skills || {}).filter(function (k) { return reviewPage.p.skills[k].prof > 0 })
                                .map(function (k) { return win.skillName(k) + " " + win.signed(reviewPage.p.skills[k].value) }).join(", ")
                    }
                    Label { text: qsTr("Attacks"); color: win.subtle }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: ((reviewPage.p || {}).attacks || []).map(function (a) { return a.name + " " + a.bonus + " (" + a.damage + ")" })
                                .filter(function (v, i, all) { return all.indexOf(v) === i }).join(", ")
                    }
                    Label { text: qsTr("Spells"); color: win.subtle; visible: (maker.draft.spells || []).length > 0 }
                    Label {
                        Layout.fillWidth: true
                        visible: (maker.draft.spells || []).length > 0
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: (maker.draft.spells || []).map(function (s) { return s.name }).join(", ")
                    }
                    Label { text: qsTr("Features"); color: win.subtle }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: ((builder.plan.levels || [])[0] || { features: [] }).features.join(", ") || qsTr("From the class table, once the wiki has answered.")
                    }
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: win.subtle
                    text: (win.mouseMode ? qsTr("Create makes the character. Then Printable sheet makes a sheet, and Equipment has what they carry.") : qsTr("Space creates the character. Then %1 makes a printable sheet, and %2 opens what they carry.").arg(win.k("makeSheet")).arg(win.k("equipment")))
                }
            }
        }
    }
}
