import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The highlighted one on the party page, as a DM wants them: for a
// character, their saves, passives, spell save DC, languages and what
// they concentrate on; for a monster, its stat block, with its attacks and
// damage to roll.
Rectangle {
    id: details
    objectName: "partyDetails"
    property var r: null
    readonly property var encounter: backend.encounter
    readonly property bool monster: !!r && r.kind === "monster"
    readonly property var block: monster && r.ref ? (encounter.blocks[r.ref] || null) : null
    // The last roll made here, for whom, and what came of it.
    property var lastRoll: null
    onRChanged: if (!r || !lastRoll || lastRoll.key !== r.key) lastRoll = null
    radius: theme.radius
    color: win.surface

    function focusConcentration() { concentrationField.forceActiveFocus(); concentrationField.selectAll() }
    function rollAttack(action) {
        const d = encounter.rollDice("1d20" + (action.hit >= 0 ? "+" : "") + action.hit)
        if (!d.ok) return
        const natural = d.rolls[0]
        lastRoll = { key: r.key, text: natural === 20 ? qsTr("%1: %2 to hit, a natural 20!").arg(action.name).arg(d.total)
                                     : natural === 1 ? qsTr("%1: a natural 1, a miss").arg(action.name)
                                     : qsTr("%1: %2 to hit (d20 %3 %4)").arg(action.name).arg(d.total).arg(natural).arg(win.signed(action.hit)) }
    }
    function rollDamage(action) {
        const d = encounter.rollDice(action.damage)
        if (!d.ok) return
        lastRoll = { key: r.key, text: qsTr("%1: %2 %3 damage (%4: %5)").arg(action.name).arg(d.total).arg(action.damageType || "")
                                          .arg(action.damage).arg(d.rolls.join(" + ")) }
    }
    function kindTitle(kind) {
        return ({ action: qsTr("Actions"), bonus: qsTr("Bonus actions"), reaction: qsTr("Reactions"),
                  legendary: qsTr("Legendary actions"), lair: qsTr("Lair actions"), mythic: qsTr("Mythic actions") })[kind] || kind
    }
    readonly property var abilities: ["str", "dex", "con", "int", "wis", "cha"]

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.margins: 14
        clip: true
        contentHeight: body.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { }

        ColumnLayout {
            id: body
            width: flick.width - 10
            spacing: 8

            Label {
                visible: !details.r
                Layout.fillWidth: true
                text: qsTr("Highlight someone to see their saves, passives and, for a monster, its stat block.")
                wrapMode: Text.Wrap
                color: win.subtle
            }

            // Who.
            Label {
                visible: !!details.r
                Layout.fillWidth: true
                text: details.r ? details.r.name : ""
                textFormat: Text.PlainText
                font.pixelSize: 20
                font.bold: true
                wrapMode: Text.Wrap
            }
            Label {
                visible: !!details.block
                Layout.fillWidth: true
                text: details.block ? [details.block.size, details.block.type, details.block.alignment,
                                       details.block.cr ? qsTr("CR %1").arg(details.block.cr) : ""]
                                      .filter(function (s) { return !!s }).join(" · ") : ""
                textFormat: Text.PlainText
                color: win.subtle
                wrapMode: Text.Wrap
            }

            // What a roll here came to.
            Label {
                objectName: "detailsRoll"
                visible: !!details.lastRoll
                Layout.fillWidth: true
                text: details.lastRoll ? details.lastRoll.text : ""
                textFormat: Text.PlainText
                font.bold: true
                color: theme.accent
                wrapMode: Text.Wrap
            }

            // Concentration, for anyone.
            RowLayout {
                visible: !!details.r
                Layout.fillWidth: true
                // Room for the field's floating label.
                Layout.topMargin: 8
                spacing: 6
                TextField {
                    id: concentrationField
                    objectName: "concentrationField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Concentrating on") + win.hint("concentration")
                    text: details.r ? details.r.concentration || "" : ""
                    maximumLength: 60
                    Material.roundedScale: theme.radius
                    onAccepted: { if (details.r) encounter.setConcentration(details.r.key, text); details.parent.forceActiveFocus() }
                    Keys.onEscapePressed: { text = details.r ? details.r.concentration || "" : ""; details.parent.forceActiveFocus() }
                }
                Button {
                    visible: !!details.r && !!details.r.concentration
                    text: qsTr("End it")
                    flat: true
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: theme.radius
                    onClicked: encounter.setConcentration(details.r.key, "")
                }
            }

            // Numbers at a glance: the passives, AC and DC.
            GridLayout {
                visible: !!details.r && (!details.monster || !!details.block)
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 12
                rowSpacing: 2
                Repeater {
                    model: {
                        const r = details.r
                        if (!r) return []
                        const out = []
                        if (r.passive !== undefined && r.passive !== null) out.push([qsTr("Passive Perception"), r.passive])
                        if (!details.monster) {
                            out.push([qsTr("Passive Insight"), r.passiveInsight])
                            out.push([qsTr("Passive Investigation"), r.passiveInvestigation])
                            if (r.spellDc) out.push([qsTr("Spell save DC"), r.spellDc])
                            if (r.languages) out.push([qsTr("Languages"), r.languages])
                        } else if (details.block) {
                            const b = details.block
                            out.push([qsTr("Armor Class"), b.ac + (b.acDetail ? " (" + b.acDetail + ")" : "")])
                            out.push([qsTr("Hit points"), b.hp + (b.dice ? " (" + b.dice + ")" : "")])
                            if (b.speed) out.push([qsTr("Speed"), b.speed])
                            if (b.senses) out.push([qsTr("Senses"), b.senses])
                            if (b.languages) out.push([qsTr("Languages"), b.languages])
                            if (b.vulnerable) out.push([qsTr("Vulnerable"), b.vulnerable])
                            if (b.resist) out.push([qsTr("Resists"), b.resist])
                            if (b.immune) out.push([qsTr("Immune"), b.immune])
                            if (b.conditionImmune) out.push([qsTr("Can't be"), b.conditionImmune])
                        }
                        return out
                    }
                    delegate: Item {
                        required property var modelData
                        required property int index
                        Layout.columnSpan: 2
                        Layout.fillWidth: true
                        implicitHeight: pair.implicitHeight
                        RowLayout {
                            id: pair
                            width: parent.width
                            Label {
                                Layout.preferredWidth: 150
                                Layout.alignment: Qt.AlignTop
                                text: modelData[0]
                                color: win.subtle
                            }
                            Label {
                                Layout.fillWidth: true
                                text: String(modelData[1])
                                textFormat: Text.PlainText
                                font.bold: true
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }
            }

            // Ability scores (a monster's) and saving throws.
            Label {
                visible: !!details.r && !!details.r.saves
                text: qsTr("Saving throws")
                font.bold: true
                Layout.topMargin: 4
            }
            RowLayout {
                visible: !!details.r && !!details.r.saves
                Layout.fillWidth: true
                spacing: 4
                Repeater {
                    model: details.abilities
                    ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        // Six equal columns.
                        Layout.preferredWidth: 1
                        Layout.minimumWidth: 0
                        spacing: 0
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: modelData.toUpperCase()
                            color: win.subtle
                            font.pixelSize: 11
                        }
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: details.r && details.r.saves ? win.signed(details.r.saves[modelData] || 0) : ""
                            font.bold: true
                            font.pixelSize: 16
                        }
                        Label {
                            visible: !!details.block && !!(details.block.abilities || {})[modelData]
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: details.block && (details.block.abilities || {})[modelData] ? qsTr("score %1").arg(details.block.abilities[modelData].score) : ""
                            color: win.subtle
                            font.pixelSize: 10
                        }
                    }
                }
            }

            // Skills: a monster's proficient ones; a character's best.
            Label {
                visible: skillsText.text !== ""
                text: qsTr("Skills")
                font.bold: true
                Layout.topMargin: 4
            }
            Label {
                id: skillsText
                Layout.fillWidth: true
                visible: text !== ""
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: win.subtle
                text: {
                    const s = details.r && details.r.skills ? details.r.skills : {}
                    let keys = Object.keys(s)
                    // A character has all eighteen: those above their ability.
                    if (!details.monster) {
                        const ability = backend.catalog.skills || {}
                        const mods = details.r ? details.r.mods || {} : {}
                        keys = keys.filter(function (k) { return s[k] > (mods[ability[k]] || 0) })
                    }
                    return keys.sort().map(function (k) { return win.skillName(k) + " " + win.signed(s[k]) }).join(", ")
                }
            }

            // A monster without its stat block.
            Label {
                visible: details.monster && !details.block
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: win.subtle
                text: !details.r ? "" : details.r.ref
                      ? (backend.loading.indexOf("creature") >= 0 ? qsTr("Fetching the stat block from Open5e…") : qsTr("The stat block couldn't be fetched. Its saves roll at +0."))
                      : qsTr("Added by hand, so there's no stat block. Its saves roll at +0.")
            }

            // Traits, then actions by kind, each attack and damage a button.
            Repeater {
                model: details.block ? details.block.traits || [] : []
                Label {
                    required property var modelData
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: modelData.name + ". " + modelData.text
                }
            }
            Repeater {
                model: details.block ? details.block.actions || [] : []
                ColumnLayout {
                    id: actionRow
                    required property var modelData
                    required property int index
                    readonly property var all: details.block.actions
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        visible: actionRow.index === 0 || actionRow.all[actionRow.index - 1].kind !== actionRow.modelData.kind
                        Layout.topMargin: 6
                        text: details.kindTitle(actionRow.modelData.kind)
                        font.bold: true
                        color: theme.accent
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Label {
                            Layout.fillWidth: true
                            text: actionRow.modelData.name + (actionRow.modelData.usage ? " (" + actionRow.modelData.usage + ")" : "")
                            textFormat: Text.PlainText
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        Button {
                            id: attackButton
                            visible: actionRow.modelData.hit !== undefined
                            text: win.signed(actionRow.modelData.hit || 0)
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: theme.radius
                            implicitHeight: 32
                            background: Rectangle {
                                radius: Math.min(4, theme.radius)
                                color: attackButton.down ? theme.colors.selection : theme.background
                                border.color: attackButton.hovered ? theme.accent : theme.colors.selection
                            }
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Roll the attack")
                            onClicked: details.rollAttack(actionRow.modelData)
                        }
                        Button {
                            id: damageButton
                            visible: !!actionRow.modelData.damage
                            text: actionRow.modelData.damage || ""
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: theme.radius
                            implicitHeight: 32
                            background: Rectangle {
                                radius: Math.min(4, theme.radius)
                                color: damageButton.down ? theme.colors.selection : theme.background
                                border.color: damageButton.hovered ? theme.accent : theme.colors.selection
                            }
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Roll the damage")
                            onClicked: details.rollDamage(actionRow.modelData)
                        }
                        Label {
                            visible: !!actionRow.modelData.save
                            text: actionRow.modelData.save ? qsTr("DC %1 %2").arg(actionRow.modelData.save.dc).arg(actionRow.modelData.save.ability.toUpperCase()) : ""
                            color: win.subtle
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: actionRow.modelData.text
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: win.subtle
                        font.pixelSize: 12
                    }
                }
            }
        }
    }
}
