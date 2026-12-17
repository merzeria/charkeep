import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Everything the level-up will change, before any of it is written.
Item {
    id: step

    readonly property var plan: backend.plan
    readonly property var choices: backend.choices
    readonly property var character: backend.character
    readonly property var levelEntry: (plan.levels || []).filter(function (l) { return l.level === plan.to })[0] || ({ features: [], changes: [] })
    readonly property var subclass: choices.subclass || ({})
    readonly property var newFeatures: (subclass.features || []).filter(function (f) { return f.level > plan.from && f.level <= plan.to })
    readonly property var raised: choices.asi || ({})

    function choose() { }

    readonly property var rows: {
        const out = []
        const hp = choices.hp
        out.push({ label: qsTr("Level"), value: qsTr("%1 %2 → %3").arg(plan.className || "").arg(plan.from).arg(plan.to) })
        if (plan.profTo !== plan.profFrom)
            out.push({ label: qsTr("Proficiency"), value: qsTr("%1 → %2, on every proficient save, skill, attack and spell").arg(win.signed(plan.profFrom)).arg(win.signed(plan.profTo)) })
        if (hp)
            out.push({ label: qsTr("Hit points"), value: hp.how === "roll" ? qsTr("+%1, rolled").arg(hp.gain) : qsTr("+%1, the average").arg(hp.gain) })
        if (plan.hitDie)
            out.push({ label: qsTr("Hit dice"), value: "+" + (plan.to - plan.from) + "d" + plan.hitDie })
        const scores = Object.keys(raised).map(function (a) {
            const was = (plan.abilities || {})[a]
            return was !== undefined ? qsTr("%1 %2 → %3").arg(win.abilityName(a)).arg(was).arg(Math.min(20, was + raised[a]))
                                     : qsTr("%1 +%2").arg(win.abilityName(a)).arg(raised[a])
        })
        if (choices.asiMode === "feat" && choices.feat)
            out.push({ label: qsTr("Feat"), value: choices.feat.name + (scores.length ? " (" + scores.join(", ") + ")" : "") })
        else if (scores.length)
            out.push({ label: qsTr("Abilities"), value: scores.join(", ") })
        if (subclass.name)
            out.push({ label: qsTr("Subclass"), value: subclass.name })
        const features = levelEntry.features.concat(newFeatures.map(function (f) { return f.name }))
        if (features.length)
            out.push({ label: qsTr("Features"), value: features.join(", ") })
        if (levelEntry.changes.length)
            out.push({ label: qsTr("Class table"), value: levelEntry.changes.map(function (c) { return c.name + " " + c.from + " → " + c.to }).join(", ") })
        if ((choices.masteries || []).length)
            out.push({ label: qsTr("Weapon mastery"), value: choices.masteries.join(", ") })
        if ((choices.spells || []).length)
            out.push({ label: qsTr("Spells"), value: choices.spells.map(function (s) { return s.name }).join(", ") })
        if (plan.slots && plan.slots.some(function (n) { return n > 0 }))
            out.push({ label: qsTr("Spell slots"), value: plan.slots.filter(function (n) { return n > 0 }).join(" / ") })
        return out
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 14

        Label {
            Layout.fillWidth: true
            text: qsTr("Ready to write level %1").arg(backend.targetLevel || step.plan.to || 0)
            font.pixelSize: 20
            font.bold: true
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: win.subtle
            textFormat: Text.PlainText
            text: (step.character.pdf || "") !== ""
                  ? qsTr("These go onto %1, with the feature names and links added to its features. The current file is kept beside it as %2.")
                    .arg(win.fileName(step.character.pdf)).arg(win.fileName(step.character.pdf) + ".bak")
                  : qsTr("%1 has no sheet linked, so this is saved to the character list only.").arg(step.character.name || "")
        }

        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: grid.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            ColumnLayout {
                id: grid
                objectName: "reviewRows"
                width: parent.width
                spacing: 10

                Repeater {
                    model: step.rows
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 24
                        Label {
                            Layout.preferredWidth: 130
                            Layout.alignment: Qt.AlignTop
                            text: modelData.label
                            color: win.subtle
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: modelData.value
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }
        }
    }
}
