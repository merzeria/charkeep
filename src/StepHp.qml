import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Hit points for the new level: the average, or a roll that stands.
Item {
    id: step

    readonly property var plan: backend.plan
    readonly property var hp: backend.choices.hp || ({})
    readonly property int bonus: (plan.conMod || 0) + (plan.hpExtraPerLevel || 0)
    readonly property int maxHp: (backend.character.hp && backend.character.hp.max) || 0

    function choose() { }

    ColumnLayout {
        anchors.fill: parent
        spacing: 16

        Label {
            Layout.fillWidth: true
            text: qsTr("How many hit points does level %1 add?").arg(backend.targetLevel || step.plan.to || 0)
            font.pixelSize: 20
            font.bold: true
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("A d%1 for each %2 level, plus your Constitution modifier (%3).")
                  .arg(step.plan.hitDie || 0).arg(step.plan.className || "").arg(win.signed(step.plan.conMod || 0))
                  + ((step.plan.hpExtraFrom || []).length > 0
                     ? " " + qsTr("%1 adds %2 more.").arg(step.plan.hpExtraFrom.join(", ")).arg(step.plan.hpExtraPerLevel)
                     : "")
            textFormat: Text.PlainText
            color: win.subtle
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 16

            ChoiceCard {
                objectName: "averageCard"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                value: "+" + (step.plan.hpAverage || 0)
                caption: (qsTr("Take the average") + win.hint("hpAverage"))
                detail: qsTr("%1 on the die, plus %2").arg(Math.floor((step.plan.hitDie || 0) / 2) + 1).arg(win.signed(step.bonus))
                chosen: step.hp.how === "average"
                available: step.hp.how !== "roll"
                onPicked: backend.chooseHp("average")
            }
            ChoiceCard {
                objectName: "rollCard"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                value: step.hp.how === "roll" ? "+" + step.hp.gain : "1d" + (step.plan.hitDie || 0) + (step.bonus ? win.signed(step.bonus) : "")
                caption: step.hp.how === "roll" ? qsTr("Rolled") : (qsTr("Roll for it") + win.hint("hpRoll"))
                detail: step.hp.how === "roll"
                        ? qsTr("%1 on the d%2, plus %3. A roll stands once it's made.").arg(step.hp.face).arg(step.plan.hitDie).arg(win.signed(step.bonus))
                        : qsTr("Rolled once, with the system's random source.")
                chosen: step.hp.how === "roll"
                onPicked: backend.chooseHp("roll")
            }
        }

        Label {
            Layout.fillWidth: true
            visible: step.hp.gain !== undefined && step.maxHp > 0
            text: qsTr("Maximum hit points %1 → %2").arg(step.maxHp).arg(step.maxHp + (step.hp.gain || 0))
            font.pixelSize: 16
        }
        Label {
            Layout.fillWidth: true
            visible: step.plan.conKnown === false
            text: qsTr("The sheet's Constitution modifier wasn't found, so it counts as +0.")
            color: theme.colors.yellow
            wrapMode: Text.Wrap
        }
        Item { Layout.fillHeight: true }
    }
}
