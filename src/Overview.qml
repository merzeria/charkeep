import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// A character between level-ups: what the last one did, and the next.
Item {
    id: overview

    readonly property var character: backend.character
    readonly property var result: backend.result
    readonly property var hp: character.hp || ({})
    readonly property var derived: backend.derived
    readonly property var resourceList: derived.resources || []
    readonly property int hitDie: derived.hitDie || 0
    readonly property int hitDiceLeft: derived.hitDiceLeft || 0
    // A dialog is open, so the window's keys wait.
    readonly property bool asking: shortRestDialog.opened || resourceDialog.opened || conditionDialog.opened

    // What happens at the table beyond hit points: death saves while down,
    // conditions, exhaustion.
    readonly property var table: (character.extras || {}).table || ({})
    readonly property bool down: (hp.max || 0) > 0 && (hp.current || 0) === 0
    readonly property var deathSaves: table.deathSaves || ({})
    readonly property int saveSuccesses: deathSaves.success || 0
    readonly property int saveFailures: deathSaves.fail || 0
    readonly property bool stable: saveSuccesses >= 3
    readonly property bool dead: saveFailures >= 3
    readonly property var conditions: {
        const on = table.conditions || []
        const out = []
        for (let i = 0; i < on.length; i++) out.push(String(on[i]))
        return out
    }
    readonly property int exhaustion: table.exhaustion || 0
    readonly property bool rules2024: character.rules === "2024"
    property string deathNote: ""
    onCharacterChanged: if (!down) deathNote = ""

    function conditionText(name) {
        const list = backend.catalog.conditions || []
        for (const c of list)
            if (c.name === name) return rules2024 && c.text2024 ? c.text2024 : c.text
        return ""
    }
    function exhaustionText(level) {
        const e = backend.catalog.exhaustion || {}
        if (rules2024) return e["2024"] || ""
        const steps = e["2014"] || []
        return steps.slice(0, level).join(" · ")
    }
    // The window's D: a death save, while down.
    function rollDeathSave() {
        if (!down || stable || dead) return
        const r = backend.rollDeathSave()
        if (r.roll === undefined) return
        deathNote = r.outcome === "revived" ? qsTr("Rolled a 20: back up with 1 hit point.")
                  : r.outcome === "two" ? qsTr("Rolled a 1: two failures.")
                  : r.outcome === "success" ? qsTr("Rolled %1: a success.").arg(r.roll)
                  : qsTr("Rolled %1: a failure.").arg(r.roll)
    }
    // The window's K.
    function openConditions() {
        conditionDialog.choice = 0
        conditionDialog.open()
    }

    // The window's H, X, R and 1-9.
    function focusHp() { hpField.forceActiveFocus() }
    function focusXp() { xpField.forceActiveFocus() }
    function openShortRest() {
        shortRestDialog.dice = Math.min(1, hitDiceLeft)
        rolledField.text = ""
        shortRestDialog.open()
    }
    function useResource(index) {
        if (index < resourceList.length && resourceList[index].left > 0)
            backend.useResource(resourceList[index].name, 1)
    }
    function rechargeText(r) {
        if (r.recharge === "short") return qsTr("back on a short rest")
        if (r.recharge === "shortOne") return qsTr("one back on a short rest, all on a long rest")
        return qsTr("back on a long rest")
    }

    Flickable {
        anchors.fill: parent
        contentHeight: column.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        ColumnLayout {
            id: column
            width: parent.width
            spacing: 18

            // The level-up that just finished, and anything to check by hand.
            Rectangle {
                objectName: "resultCard"
                Layout.fillWidth: true
                visible: overview.result.ok === true
                implicitHeight: resultColumn.implicitHeight + 32
                radius: theme.radius
                color: Qt.alpha(theme.colors.green, 0.12)
                border.color: theme.colors.green

                ColumnLayout {
                    id: resultColumn
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 6
                    Label {
                        objectName: "resultTitle"
                        Layout.fillWidth: true
                        text: qsTr("%1 is now level %2").arg(overview.result.name || "").arg(overview.result.level || 0)
                        textFormat: Text.PlainText
                        font.pixelSize: 18
                        font.bold: true
                        wrapMode: Text.Wrap
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: (overview.result.pdf || "") !== ""
                        text: qsTr("Written to %1. The previous version is kept beside it as %2.")
                              .arg(win.fileName(overview.result.pdf)).arg(win.fileName(overview.result.pdf) + ".bak")
                        textFormat: Text.PlainText
                        color: win.subtle
                        wrapMode: Text.Wrap
                    }
                    Repeater {
                        model: overview.result.notes || []
                        delegate: Label {
                            required property var modelData
                            Layout.fillWidth: true
                            text: "• " + win.noteText(modelData)
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }

            // What a sheet write or a new character just did.
            Rectangle {
                objectName: "noticeCard"
                Layout.fillWidth: true
                visible: (backend.notice.kind || "") !== ""
                implicitHeight: noticeColumn.implicitHeight + 32
                radius: theme.radius
                color: Qt.alpha(theme.colors.green, 0.12)
                border.color: theme.colors.green

                ColumnLayout {
                    id: noticeColumn
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 6
                    Label {
                        objectName: "noticeTitle"
                        Layout.fillWidth: true
                        font.pixelSize: 18
                        font.bold: true
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: {
                            const n = backend.notice
                            if (n.kind === "created") return qsTr("%1 is ready").arg(n.name || "")
                            if (n.kind === "imported") return qsTr("%1 is added").arg(n.name || "")
                            if (n.kind === "received") return qsTr("%1 is added").arg(n.name || "")
                            if (n.kind === "shared") return qsTr("%1 is ready to share").arg(n.name || "")
                            if (n.kind === "applied") return qsTr("Equipment written to %1").arg(win.fileName(n.path))
                            if (n.kind === "sheet") return qsTr("A printable sheet is ready")
                            if (n.kind === "card") return qsTr("A character card is ready")
                            if (n.kind === "spellcards") return qsTr("Spell cards are ready")
                            if (n.kind === "shortRest") return qsTr("%1 took a short rest").arg(n.name || "")
                            if (n.kind === "longRest") return qsTr("%1 took a long rest").arg(n.name || "")
                            return ""
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: win.subtle
                        textFormat: Text.PlainText
                        text: {
                            const n = backend.notice
                            if (n.kind === "created") return (win.mouseMode ? qsTr("Equipment has what they carry, and Printable sheet makes one, which becomes their sheet.") : qsTr("Press %1 for what they carry, or %2 to make a printable sheet, which becomes their sheet.").arg(win.k("equipment")).arg(win.k("makeSheet")))
                            if (n.kind === "imported") return n.copied ? qsTr("Their sheet is copied to %1, and the copy is the one Character Keeper writes to. The original is left as it was.").arg(n.path)
                                                                       : qsTr("Their sheet is %1.").arg(n.path)
                            if (n.kind === "shared") return qsTr("Saved as %1, with %2. Send the file to whoever should have them: a double-click on it adds them to their Character Keeper.")
                                                            .arg(n.path).arg(n.sheet && n.pictures ? qsTr("their pictures and sheet") : n.sheet ? qsTr("their sheet") : n.pictures ? qsTr("their pictures") : qsTr("everything about them"))
                            if (n.kind === "received") return n.path ? qsTr("From a shared file, with their sheet, now %1. The shared file is left as it was.").arg(n.path)
                                                                     : qsTr("From a shared file. The shared file is left as it was.")
                            if (n.kind === "applied") return qsTr("Attacks, Armor Class, gear, coins and attunement. The previous version is kept beside it as %1.").arg(win.fileName(n.path) + ".bak")
                            if (n.kind === "spellcards") return qsTr("%Ln cards, nine to a page, saved as %1. Cut along the lines; a long spell goes on over the next card.", "", n.count || 0).arg(n.path)
                            if (n.kind === "card") return qsTr("Saved as %1: their picture, who they are and the numbers the table asks about, on one page.").arg(n.path)
                            if (n.kind === "sheet") return (n.linked ? qsTr("Saved as %1, and it's now this character's sheet: level-ups and equipment are written to it.")
                                                                  : qsTr("Saved as %1. The character's own sheet stays as it was.")).arg(n.path)
                            const back = (n.back || []).length > 0 ? qsTr("Back: %1.").arg(n.back.map(function (b) { return b === "@slots" ? qsTr("Spell slots") : b === "@exhaustion" ? qsTr("a level of exhaustion") : b }).join(", ")) : ""
                            if (n.kind === "shortRest") {
                                const dice = n.dice > 0 ? qsTr("%Ln hit dice spent, %1 hit points regained.", "", n.dice).arg(n.healed)
                                                        : qsTr("No hit dice spent.")
                                const rolls = (n.rolls || []).length > 0 ? qsTr("Rolled %1, with %2 Constitution on each.")
                                                                           .arg(n.rolls.join(", ")).arg(win.signed(n.con || 0)) : ""
                                return [dice, rolls, back].filter(function (t) { return t }).join(" ")
                            }
                            if (n.kind === "longRest")
                                return [overview.character.rules === "2024" ? qsTr("Hit points and hit dice are back.")
                                                                            : qsTr("Hit points are back, and half the hit dice."), back]
                                       .filter(function (t) { return t }).join(" ")
                            return ""
                        }
                    }
                    Repeater {
                        model: backend.notice.notes || []
                        delegate: Label {
                            required property var modelData
                            Layout.fillWidth: true
                            text: "• " + win.noteText(modelData)
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                        }
                    }
                    Button {
                        objectName: "showSharedButton"
                        visible: backend.notice.kind === "shared"
                        text: qsTr("Show the folder")
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.openDataFolder()
                    }
                    Button {
                        visible: backend.notice.kind === "sheet" || backend.notice.kind === "card" || backend.notice.kind === "spellcards"
                        text: qsTr("Open it to print")
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.openNoticeFile()
                    }
                }
            }

            // The next level-up.
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: nextColumn.implicitHeight + 48
                radius: theme.radius
                color: win.surface

                ColumnLayout {
                    id: nextColumn
                    anchors.fill: parent
                    anchors.margins: 24
                    spacing: 10

                    Label {
                        objectName: "nextLevel"
                        text: backend.targetLevel > 0
                              ? qsTr("Level %1 → %2").arg(overview.character.sheetLevel || 1).arg(backend.targetLevel)
                              : qsTr("Level %1").arg(overview.character.sheetLevel || 1)
                        font.pixelSize: 32
                        font.bold: true
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: win.subtle
                        text: (overview.character.sheetLevel || 1) >= 20
                              ? qsTr("Level 20 is as far as the rules go.")
                              : overview.character.due
                                ? qsTr("Ready for level %1: hit points, any new choices, and every number that changes, step by step, written to the sheet at the end.").arg(backend.targetLevel)
                                : overview.character.milestone
                                  ? qsTr("Milestone levelling: level up when your table does.")
                                  : qsTr("%1 XP, %2 more to reach level %3.")
                                    .arg((overview.character.xp || 0).toLocaleString(Qt.locale(translator.language), "f", 0))
                                    .arg(backend.xpNeeded.toLocaleString(Qt.locale(translator.language), "f", 0))
                                    .arg((overview.character.sheetLevel || 1) + 1)
                    }
                    // XP, or for milestone levelling the level, as the table
                    // hands it out.
                    TextField {
                        id: xpField
                        objectName: "xpField"
                        Layout.fillWidth: true
                        Layout.maximumWidth: 420
                        property bool bad: false
                        placeholderText: overview.character.milestone ? (qsTr("Set the level") + win.hint("xp")) : (qsTr("Give XP") + win.hint("xp"))
                        Material.roundedScale: theme.radius
                        Material.accent: bad ? theme.colors.red : theme.accent
                        onTextEdited: bad = false
                        onAccepted: {
                            if (backend.giveXp(text)) {
                                text = ""
                                listPane.forceActiveFocus()
                            } else {
                                bad = true
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: xpField.bad ? theme.colors.red : win.subtle
                        font.pixelSize: 12
                        text: overview.character.milestone ? qsTr("4 sets the level, +1 raises it by one.")
                                                           : qsTr("300 adds XP, -50 takes it away, =6500 sets it.")
                    }
                    Button {
                        id: levelButton
                        objectName: "levelUpButton"
                        Layout.topMargin: 6
                        visible: backend.targetLevel > 0
                        text: qsTr("Level up to %1").arg(backend.targetLevel)
                        highlighted: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.startLevelUp()
                        contentItem: Label {
                            text: levelButton.text
                            font: levelButton.font
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }

            // Hit points, as they go at the table.
            Rectangle {
                objectName: "hpCard"
                Layout.fillWidth: true
                implicitHeight: hpColumn.implicitHeight + 48
                radius: theme.radius
                color: win.surface

                ColumnLayout {
                    id: hpColumn
                    anchors.fill: parent
                    anchors.margins: 24
                    spacing: 10

                    RowLayout {
                        spacing: 10
                        Label {
                            text: qsTr("Hit points")
                            font.bold: true
                            color: win.subtle
                            Layout.alignment: Qt.AlignBaseline
                        }
                        Label {
                            objectName: "hpNow"
                            visible: (overview.hp.max || 0) > 0
                            text: qsTr("%1 / %2").arg(overview.hp.current || 0).arg(overview.hp.max || 0)
                            font.pixelSize: 24
                            font.bold: true
                            Layout.alignment: Qt.AlignBaseline
                        }
                        Label {
                            visible: (overview.hp.temp || 0) > 0
                            text: qsTr("+%1 temporary").arg(overview.hp.temp || 0)
                            color: theme.accent
                            font.bold: true
                            Layout.alignment: Qt.AlignBaseline
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        visible: (overview.hp.max || 0) > 0
                        implicitHeight: 6
                        radius: Math.min(3, theme.radius)
                        color: Qt.alpha(theme.foreground, 0.12)
                        Rectangle {
                            width: parent.width * Math.min(1, (overview.hp.current || 0) / Math.max(1, overview.hp.max || 1))
                            height: parent.height
                            radius: parent.radius
                            color: (overview.hp.current || 0) * 4 <= (overview.hp.max || 0) ? theme.colors.red : theme.accent
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: (overview.hp.max || 0) <= 0
                        wrapMode: Text.Wrap
                        color: win.subtle
                        text: qsTr("No hit points yet. Type max and the maximum, such as max 12.")
                    }
                    // At 0 hit points: three successes to stabilise, three
                    // failures and the character dies.
                    ColumnLayout {
                        objectName: "deathSaves"
                        Layout.fillWidth: true
                        visible: overview.down
                        spacing: 6
                        RowLayout {
                            spacing: 14
                            Label {
                                text: overview.dead ? qsTr("Dead") : overview.stable ? qsTr("Stable") : qsTr("Death saves")
                                font.bold: true
                                color: overview.dead ? theme.colors.red : theme.accent
                            }
                            Repeater {
                                model: [{ success: true, label: qsTr("Successes") }, { success: false, label: qsTr("Failures") }]
                                RowLayout {
                                    id: saveGroup
                                    required property var modelData
                                    readonly property int count: modelData.success ? overview.saveSuccesses : overview.saveFailures
                                    spacing: 5
                                    Label {
                                        text: saveGroup.modelData.label
                                        color: win.subtle
                                        font.pixelSize: 12
                                    }
                                    Repeater {
                                        model: 3
                                        Rectangle {
                                            required property int index
                                            readonly property bool marked: index < saveGroup.count
                                            objectName: (saveGroup.modelData.success ? "success" : "failure") + index
                                            implicitWidth: 14
                                            implicitHeight: 14
                                            radius: 7
                                            color: marked ? (saveGroup.modelData.success ? theme.accent : theme.colors.red) : "transparent"
                                            border.color: saveGroup.modelData.success ? theme.accent : theme.colors.red
                                            border.width: 1.5
                                            // A click marks one more, or takes the last one back.
                                            TapHandler {
                                                onTapped: backend.markDeathSave(saveGroup.modelData.success, parent.marked ? -1 : 1)
                                            }
                                        }
                                    }
                                }
                            }
                            Item { Layout.fillWidth: true }
                            Button {
                                objectName: "deathSaveButton"
                                visible: !overview.stable && !overview.dead
                                text: (qsTr("Roll a death save") + win.hint("deathSave"))
                                flat: true
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: overview.rollDeathSave()
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            font.pixelSize: 12
                            color: win.subtle
                            text: [overview.deathNote,
                                   overview.dead ? qsTr("Three failures.")
                                   : overview.stable ? qsTr("No more saves; healing brings them back up.")
                                   : qsTr("10 or more succeeds; a 1 is two failures, a 20 brings them back with 1 hit point. Damage while down is a failure. Click a circle to mark one by hand.")]
                                  .filter(function (t) { return t }).join(" ")
                        }
                    }
                    Label {
                        objectName: "hitDice"
                        visible: overview.hitDie > 0
                        color: win.subtle
                        text: qsTr("Hit dice: %1 of %2 left (%3)").arg(overview.hitDiceLeft).arg(backend.derived.level || overview.character.sheetLevel || 1)
                                                                  .arg(overview.derived.hitDiceTotal || ("d" + overview.hitDie))
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        TextField {
                            id: hpField
                            objectName: "hpField"
                            Layout.fillWidth: true
                            Layout.maximumWidth: 420
                            property bool bad: false
                            placeholderText: (qsTr("Damage or healing") + win.hint("hp"))
                            Material.roundedScale: theme.radius
                            Material.accent: bad ? theme.colors.red : theme.accent
                            onTextEdited: bad = false
                            onAccepted: {
                                if (backend.changeHp(text)) {
                                    text = ""
                                    listPane.forceActiveFocus()
                                } else {
                                    bad = true
                                }
                            }
                        }
                        Button {
                            text: (qsTr("Short rest") + win.hint("shortRest"))
                            flat: true
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: overview.openShortRest()
                        }
                        Button {
                            text: (qsTr("Long rest") + win.hint("longRest"))
                            flat: true
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.longRest()
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: hpField.bad ? theme.colors.red : win.subtle
                        font.pixelSize: 12
                        text: qsTr("7 is damage, which temporary hit points take first. +5 heals, t5 gives temporary hit points, =30 sets them, max 40 sets the maximum.")
                    }
                }
            }

            // Conditions and exhaustion, with what each does.
            Rectangle {
                objectName: "conditionsCard"
                Layout.fillWidth: true
                implicitHeight: conditionColumn.implicitHeight + 48
                radius: theme.radius
                color: win.surface

                ColumnLayout {
                    id: conditionColumn
                    anchors.fill: parent
                    anchors.margins: 24
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            text: qsTr("Conditions")
                            font.bold: true
                            color: win.subtle
                            Layout.fillWidth: true
                        }
                        Button {
                            objectName: "conditionsButton"
                            text: (qsTr("Change") + win.hint("conditions"))
                            flat: true
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: overview.openConditions()
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: overview.conditions.length === 0 && overview.exhaustion === 0
                        color: win.subtle
                        wrapMode: Text.Wrap
                        text: (win.mouseMode ? qsTr("None. Change adds one, such as Poisoned or Prone, or a level of exhaustion.") : qsTr("None. %1 adds one, such as Poisoned or Prone, or a level of exhaustion.").arg(win.k("conditions")))
                    }
                    Repeater {
                        model: overview.conditions.concat(overview.exhaustion > 0 ? ["@exhaustion"] : [])
                        ColumnLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                text: modelData === "@exhaustion" ? qsTr("Exhaustion %1").arg(overview.exhaustion) : modelData
                                font.bold: true
                                color: theme.accent
                            }
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                text: modelData === "@exhaustion" ? overview.exhaustionText(overview.exhaustion) : overview.conditionText(modelData)
                            }
                        }
                    }
                }
            }

            // Class resources: what the character spends at the table and gets
            // back by resting.
            Rectangle {
                objectName: "resourcesCard"
                Layout.fillWidth: true
                implicitHeight: resourceColumn.implicitHeight + 48
                radius: theme.radius
                color: win.surface

                ColumnLayout {
                    id: resourceColumn
                    anchors.fill: parent
                    anchors.margins: 24
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            text: qsTr("Resources")
                            font.bold: true
                            color: win.subtle
                            Layout.fillWidth: true
                        }
                        Button {
                            objectName: "addResourceButton"
                            text: qsTr("Add your own")
                            flat: true
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: {
                                resourceName.text = ""
                                resourceMax.text = ""
                                resourceDialog.recharge = "long"
                                resourceDialog.problem = ""
                                resourceDialog.open()
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: overview.resourceList.length === 0
                        wrapMode: Text.Wrap
                        color: win.subtle
                        text: qsTr("None from the class at this level. Add your own, such as Grit or a magic item's charges.")
                    }
                    Repeater {
                        model: overview.resourceList
                        delegate: RowLayout {
                            id: row
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            spacing: 12
                            Label {
                                text: row.index < 9 ? String(row.index + 1) : ""
                                color: win.subtle
                                font.bold: true
                                Layout.preferredWidth: 14
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: row.modelData.name
                                    textFormat: Text.PlainText
                                    font.bold: true
                                }
                                Label {
                                    text: overview.rechargeText(row.modelData)
                                    color: win.subtle
                                    font.pixelSize: 12
                                }
                            }
                            // A box for each use, filled while it's left; a
                            // count for big pools like Lay on Hands.
                            Row {
                                visible: row.modelData.max <= 10
                                spacing: 4
                                Repeater {
                                    model: row.modelData.max <= 10 ? row.modelData.max : 0
                                    delegate: Rectangle {
                                        required property int index
                                        width: 14
                                        height: 14
                                        radius: Math.min(3, theme.radius)
                                        color: index < row.modelData.left ? theme.accent : "transparent"
                                        border.color: index < row.modelData.left ? theme.accent : theme.colors.selection
                                    }
                                }
                            }
                            Label {
                                text: qsTr("%1 / %2").arg(row.modelData.left).arg(row.modelData.max)
                                font.bold: true
                                Layout.preferredWidth: 56
                                horizontalAlignment: Text.AlignRight
                            }
                            Button {
                                text: qsTr("Use")
                                flat: true
                                enabled: row.modelData.left > 0
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.useResource(row.modelData.name, 1)
                            }
                            Button {
                                text: qsTr("Give back")
                                flat: true
                                enabled: row.modelData.used > 0
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.useResource(row.modelData.name, -1)
                            }
                            Button {
                                text: qsTr("Remove")
                                flat: true
                                visible: row.modelData.custom
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.removeResource(row.modelData.name)
                            }
                        }
                    }
                }
            }

            // The character's pages beyond the level-up.
            Flow {
                Layout.fillWidth: true
                spacing: 8
                Button {
                    text: (qsTr("Equipment") + win.hint("equipment"))
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: win.mode = "equipment"
                }
                Button {
                    text: (qsTr("Bonuses and traits") + win.hint("extras"))
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: win.mode = "extras"
                }
                Button {
                    objectName: "spellsButton"
                    text: (qsTr("Spells") + win.hint("spells"))
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: win.mode = "spells"
                }
                Button {
                    objectName: "featuresButton"
                    text: (qsTr("Features") + win.hint("features"))
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: win.mode = "features"
                }
                Button {
                    objectName: "sheetButton"
                    text: backend.loading.indexOf("fill") >= 0 ? qsTr("Making the sheet…") : (qsTr("Printable sheet") + win.hint("makeSheet"))
                    enabled: backend.loading.indexOf("fill") < 0
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: backend.makeSheet()
                }
                Button {
                    visible: backend.guideUrl !== ""
                    text: (qsTr("Class guide on rpgbot.net") + win.hint("guide"))
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: backend.openGuide()
                }
            }

            // What the app knows about the character beyond the sheet.
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 24
                rowSpacing: 10

                Label { text: qsTr("At a glance"); color: win.subtle }
                Label {
                    objectName: "glance"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: qsTr("AC %1 · Initiative %2 · Speed %3")
                          .arg(backend.derived.ac || 10).arg(win.signed(backend.derived.initiative || 0))
                          .arg(backend.derived.speed || "—")
                }
                Label { text: qsTr("Attacks"); color: win.subtle }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: (backend.derived.attacks || []).map(function (a) { return a.name + " " + a.bonus + " (" + a.damage + ")" }).join(", ")
                }

                Label { text: qsTr("Subclass"); color: win.subtle }
                Label {
                    Layout.fillWidth: true
                    text: overview.character.subclass && overview.character.subclass.name
                          ? overview.character.subclass.name
                          : qsTr("Not known yet. The next level-up asks once its level is reached.")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                Label { text: qsTr("Sheet"); color: win.subtle }
                Label {
                    Layout.fillWidth: true
                    text: overview.character.pdf || (win.mouseMode ? qsTr("None linked. Printable sheet makes one, or Add from PDF adds the character again from their own PDF.") : qsTr("None linked. Press %1 to make a printable one, or %2 to add the character again from their own PDF.").arg(win.k("makeSheet")).arg(win.k("addFromPdf")))
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                }
                Label {
                    visible: (overview.character.feats || []).length > 0
                    text: qsTr("Feats")
                    color: win.subtle
                }
                Label {
                    Layout.fillWidth: true
                    visible: (overview.character.feats || []).length > 0
                    text: (overview.character.feats || []).join(", ")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                Label {
                    visible: (overview.character.spells || []).length > 0
                    text: qsTr("Spells")
                    color: win.subtle
                }
                Label {
                    Layout.fillWidth: true
                    visible: (overview.character.spells || []).length > 0
                    text: (overview.character.spells || []).join(", ")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    // Conditions on or off: ↑↓ to one, Enter or Space to switch it; on
    // exhaustion, ← → change the level.
    Dialog {
        id: conditionDialog
        objectName: "conditionDialog"
        property int choice: 0
        readonly property var names: (backend.catalog.conditions || []).map(function (c) { return c.name })
        anchors.centerIn: Overlay.overlay
        width: Math.min(460, win.width - 40)
        modal: true
        focus: true
        title: qsTr("Conditions")
        standardButtons: Dialog.Close
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onClosed: listPane.forceActiveFocus()

        function act(i) {
            if (i < names.length) backend.toggleCondition(names[i])
        }

        contentItem: ColumnLayout {
            spacing: 0
            focus: true
            Keys.onUpPressed: conditionDialog.choice = Math.max(0, conditionDialog.choice - 1)
            Keys.onDownPressed: conditionDialog.choice = Math.min(conditionDialog.names.length, conditionDialog.choice + 1)
            Keys.onReturnPressed: conditionDialog.act(conditionDialog.choice)
            Keys.onEnterPressed: conditionDialog.act(conditionDialog.choice)
            Keys.onSpacePressed: conditionDialog.act(conditionDialog.choice)
            Keys.onLeftPressed: if (conditionDialog.choice === conditionDialog.names.length) backend.setExhaustion(overview.exhaustion - 1)
            Keys.onRightPressed: if (conditionDialog.choice === conditionDialog.names.length) backend.setExhaustion(overview.exhaustion + 1)
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: conditionDialog.names
                Rectangle {
                    id: conditionRow
                    required property var modelData
                    required property int index
                    readonly property bool on: overview.conditions.indexOf(modelData) >= 0
                    Layout.fillWidth: true
                    implicitHeight: 30
                    radius: Math.min(4, theme.radius)
                    color: index === conditionDialog.choice ? theme.colors.selection : "transparent"
                    TapHandler { onTapped: { conditionDialog.choice = index; conditionDialog.act(index) } }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        Rectangle {
                            implicitWidth: 12
                            implicitHeight: 12
                            radius: Math.min(3, theme.radius)
                            color: conditionRow.on ? theme.accent : "transparent"
                            border.color: conditionRow.on ? theme.accent : win.subtle
                            border.width: 1.5
                        }
                        Label {
                            Layout.fillWidth: true
                            text: modelData
                            font.bold: conditionRow.on
                        }
                    }
                }
            }
            Rectangle {
                objectName: "exhaustionRow"
                Layout.fillWidth: true
                implicitHeight: 36
                radius: Math.min(4, theme.radius)
                color: conditionDialog.choice === conditionDialog.names.length ? theme.colors.selection : "transparent"
                TapHandler { onTapped: conditionDialog.choice = conditionDialog.names.length }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 4
                    Label {
                        Layout.fillWidth: true
                        text: (qsTr("Exhaustion") + win.fixedHint("← →"))
                        font.bold: overview.exhaustion > 0
                    }
                    Button {
                        text: "−"
                        flat: true
                        enabled: overview.exhaustion > 0
                        focusPolicy: Qt.NoFocus
                        Material.roundedScale: theme.radius
                        onClicked: backend.setExhaustion(overview.exhaustion - 1)
                    }
                    Label {
                        objectName: "exhaustionLevel"
                        text: overview.exhaustion
                        font.bold: true
                    }
                    Button {
                        text: "+"
                        flat: true
                        enabled: overview.exhaustion < 6
                        focusPolicy: Qt.NoFocus
                        Material.roundedScale: theme.radius
                        onClicked: backend.setExhaustion(overview.exhaustion + 1)
                    }
                }
            }
        }
    }

    // A short rest: how many hit dice to spend, and the roll if the player
    // rolled at the table.
    Dialog {
        id: shortRestDialog
        objectName: "shortRestDialog"
        property int dice: 0
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("Short rest")
        standardButtons: Dialog.Ok | Dialog.Cancel
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onAccepted: {
            const rolled = rolledField.text.trim() === "" ? -1 : parseInt(rolledField.text, 10)
            backend.shortRest(dice, isNaN(rolled) ? -1 : rolled)
        }
        Component.onCompleted: standardButton(Dialog.Ok).text = qsTr("Rest")

        // The roll's field has the keys: digits for the roll, ↑ ↓ for the
        // number of dice, Enter to rest.
        onOpened: rolledField.forceActiveFocus()

        ColumnLayout {
            implicitWidth: 380
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: overview.hitDie > 0 ? qsTr("Hit dice to spend (%1, %2 left). ↑ ↓ change it.").arg(overview.derived.hitDice || ("d" + overview.hitDie)).arg(overview.hitDiceLeft)
                                          : qsTr("This class has no hit dice the app knows.")
            }
            RowLayout {
                spacing: 12
                Button {
                    text: "−"
                    font.pixelSize: 22
                    flat: true
                    enabled: shortRestDialog.dice > 0
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: theme.radius
                    onClicked: shortRestDialog.dice -= 1
                }
                Label {
                    objectName: "shortRestDice"
                    text: String(shortRestDialog.dice)
                    font.pixelSize: 24
                    font.bold: true
                }
                Button {
                    text: "+"
                    font.pixelSize: 22
                    flat: true
                    enabled: shortRestDialog.dice < overview.hitDiceLeft
                    focusPolicy: Qt.NoFocus
                    Material.roundedScale: theme.radius
                    onClicked: shortRestDialog.dice += 1
                }
            }
            TextField {
                id: rolledField
                objectName: "rolledField"
                Layout.fillWidth: true
                placeholderText: qsTr("Rolled at the table? The dice's total")
                Keys.onUpPressed: shortRestDialog.dice = Math.min(overview.hitDiceLeft, shortRestDialog.dice + 1)
                Keys.onDownPressed: shortRestDialog.dice = Math.max(0, shortRestDialog.dice - 1)
                validator: IntValidator { bottom: 0; top: 999 }
                Material.roundedScale: theme.radius
                onAccepted: shortRestDialog.accept()
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: win.subtle
                font.pixelSize: 12
                text: qsTr("Left empty, the app rolls. Constitution is added to each die. Resources that come back on a short rest come back either way.")
            }
        }
    }

    // A resource of the character's own. One the rules know, such as Grit,
    // needs only its name.
    Dialog {
        id: resourceDialog
        objectName: "resourceDialog"
        property string recharge: "long"
        property string problem: ""
        readonly property var known: backend.knownResource(resourceName.text)
        readonly property bool isKnown: known.name !== undefined
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("Add a resource")
        standardButtons: Dialog.Ok | Dialog.Cancel
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onOpened: resourceName.forceActiveFocus()
        // Stays open, saying why, until something can be added.
        onAccepted: {
            problem = backend.addResource(resourceName.text, parseInt(resourceMax.text, 10) || 0, recharge)
            if (problem !== "") open()
        }
        Component.onCompleted: standardButton(Dialog.Ok).text = qsTr("Add")

        ColumnLayout {
            implicitWidth: 380
            spacing: 10
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            TextField {
                id: resourceName
                objectName: "resourceName"
                Layout.fillWidth: true
                placeholderText: qsTr("Name, such as Grit")
                maximumLength: 40
                Material.roundedScale: theme.radius
                onTextEdited: resourceDialog.problem = ""
                onAccepted: resourceDialog.accept()
            }
            Label {
                Layout.fillWidth: true
                visible: resourceDialog.isKnown
                wrapMode: Text.Wrap
                text: resourceDialog.isKnown ? qsTr("%1: %2, %3. The app keeps the number right as the character levels.")
                                               .arg(resourceDialog.known.name).arg(resourceDialog.known.max)
                                               .arg(overview.rechargeText(resourceDialog.known)) : ""
            }
            TextField {
                id: resourceMax
                objectName: "resourceMax"
                Layout.fillWidth: true
                visible: !resourceDialog.isKnown
                placeholderText: qsTr("How many uses")
                validator: IntValidator { bottom: 1; top: 99 }
                Material.roundedScale: theme.radius
                onTextEdited: resourceDialog.problem = ""
                onAccepted: resourceDialog.accept()
            }
            Flow {
                Layout.fillWidth: true
                visible: !resourceDialog.isKnown
                spacing: 8
                Pill { text: qsTr("Back on a short rest"); on: resourceDialog.recharge === "short"; onClicked: resourceDialog.recharge = "short" }
                Pill { text: qsTr("Back on a long rest"); on: resourceDialog.recharge === "long"; onClicked: resourceDialog.recharge = "long" }
            }
            Label {
                Layout.fillWidth: true
                visible: resourceDialog.problem !== ""
                wrapMode: Text.Wrap
                color: theme.colors.red
                text: resourceDialog.problem === "exists" ? qsTr("The character already has one by that name.")
                    : resourceDialog.problem === "max" ? qsTr("Give it between 1 and 99 uses.")
                    : resourceDialog.problem === "name" ? qsTr("Give it a name.")
                    : qsTr("It couldn't be saved.")
            }
        }
    }
}
