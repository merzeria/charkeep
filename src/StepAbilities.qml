import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The Ability Score Improvement: two points across the scores, or a feat,
// which in the 2024 rules usually brings one point of its own.
Item {
    id: step

    readonly property var abilities: ["str", "dex", "con", "int", "wis", "cha"]
    readonly property var scores: backend.plan.abilities || ({})
    readonly property var raised: backend.choices.asi || ({})
    readonly property bool featMode: backend.choices.asiMode === "feat"
    readonly property string chosenFeat: backend.choices.feat ? backend.choices.feat.name : ""
    property int highlighted: 0

    readonly property var shownFeats: {
        const query = search.text.trim().toLowerCase()
        const late = (backend.plan.to || 0) >= 19
        return backend.feats.filter(function (feat) {
            if (query !== "") return feat.name.toLowerCase().indexOf(query) >= 0
            // At an ASI level the 2024 rules allow a General feat, and an
            // Epic Boon from level 19. Searching shows every feat.
            return feat.category === "" || feat.category === "General Feats" || (late && feat.category === "Epic Boon Feats")
        })
    }
    readonly property bool customFeat: search.text.trim() !== ""
        && !shownFeats.some(function (feat) { return feat.name.toLowerCase() === search.text.trim().toLowerCase() })

    function mod(score) { return Math.floor((score - 10) / 2) }
    function move(delta) {
        if (featMode) featList.currentIndex = Math.max(0, Math.min(featList.count - 1, featList.currentIndex + delta))
        else highlighted = Math.max(0, Math.min(5, highlighted + delta))
    }
    function adjust(delta) { if (!featMode) backend.changeAbility(abilities[highlighted], delta) }
    function choose() {
        if (featMode && featList.currentIndex >= 0 && featList.currentIndex < shownFeats.length)
            backend.chooseFeat(shownFeats[featList.currentIndex])
    }
    function focusSearch() { if (featMode) search.forceActiveFocus() }

    ColumnLayout {
        anchors.fill: parent
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: qsTr("Ability Score Improvement")
                font.pixelSize: 20
                font.bold: true
                elide: Text.ElideRight
            }
            Pill {
                objectName: "scoresMode"
                text: qsTr("Ability scores")
                on: !step.featMode
                onClicked: backend.setAsiMode("scores")
            }
            Pill {
                objectName: "featMode"
                text: (qsTr("A feat") + win.hint("featToggle"))
                on: step.featMode
                onClicked: backend.setAsiMode("feat")
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: win.subtle
            text: step.featMode
                  ? qsTr("Pick a feat. Its name goes into the sheet's features with a link to its page; anything else it changes, such as a new proficiency, is yours to add.")
                  : qsTr("Raise one score by 2, or two scores by 1, to at most 20. Saves, skills, attacks and anything else that uses them follow.")
        }

        // Ability scores: two points to spend.
        ColumnLayout {
            Layout.fillWidth: true
            visible: !step.featMode
            spacing: 4

            Repeater {
                model: step.abilities
                delegate: Rectangle {
                    id: row
                    required property string modelData
                    required property int index
                    readonly property bool known: step.scores[modelData] !== undefined
                    readonly property int score: known ? step.scores[modelData] : 0
                    readonly property int added: step.raised[modelData] || 0
                    Layout.fillWidth: true
                    implicitHeight: 46
                    radius: Math.min(4, theme.radius)
                    color: index === step.highlighted ? theme.colors.selection : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 8
                        spacing: 12
                        Label {
                            Layout.preferredWidth: 130
                            text: win.abilityName(row.modelData)
                            font.bold: row.added > 0
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.preferredWidth: 90
                            text: row.known ? qsTr("%1 (%2)").arg(row.score).arg(win.signed(step.mod(row.score))) : "—"
                            color: win.subtle
                        }
                        Button {
                            text: "−"
                            flat: true
                            enabled: row.added > 0
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: { step.highlighted = row.index; backend.changeAbility(row.modelData, -1) }
                        }
                        Label {
                            Layout.preferredWidth: 28
                            horizontalAlignment: Text.AlignHCenter
                            text: row.added > 0 ? "+" + row.added : "0"
                            font.bold: row.added > 0
                            color: row.added > 0 ? theme.accent : win.subtle
                        }
                        Button {
                            objectName: "raise-" + row.modelData
                            text: "+"
                            flat: true
                            enabled: backend.pointsLeft > 0 && (!row.known || row.score + row.added < 20)
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: { step.highlighted = row.index; backend.changeAbility(row.modelData, 1) }
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: row.added > 0 && row.known
                            text: qsTr("→ %1 (%2)").arg(row.score + row.added).arg(win.signed(step.mod(row.score + row.added)))
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        Item { Layout.fillWidth: true; visible: !(row.added > 0 && row.known) }
                    }
                }
            }
            Label {
                objectName: "pointsLeft"
                Layout.topMargin: 6
                text: qsTr("%Ln points left", "", backend.pointsLeft)
                color: backend.pointsLeft > 0 ? theme.accent : win.subtle
                font.bold: true
            }
        }

        Item {
            Layout.fillHeight: true
            visible: !step.featMode
        }

        // A feat, with the point most 2024 feats bring.
        TextField {
            id: search
            objectName: "featSearch"
            Layout.fillWidth: true
            visible: step.featMode
            placeholderText: qsTr("Search feats")
            Material.roundedScale: theme.radius
            onTextChanged: featList.currentIndex = 0
            onAccepted: {
                if (step.shownFeats.length > 0) backend.chooseFeat(step.shownFeats[Math.max(0, featList.currentIndex)])
                else if (text.trim() !== "") backend.chooseFeat({ name: text.trim() })
            }
        }
        ListView {
            id: featList
            objectName: "featList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: step.featMode
            clip: true
            spacing: 2
            model: step.shownFeats
            highlightMoveDuration: 0
            delegate: Rectangle {
                id: featRow
                required property var modelData
                required property int index
                readonly property bool picked: modelData.name === step.chosenFeat
                width: ListView.view.width
                height: 40
                radius: Math.min(4, theme.radius)
                color: picked ? Qt.alpha(theme.accent, 0.18) : index === featList.currentIndex ? theme.colors.selection : "transparent"
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    Label {
                        Layout.fillWidth: true
                        text: (featRow.picked ? "✓ " : "") + featRow.modelData.name
                        textFormat: Text.PlainText
                        font.bold: featRow.picked
                        elide: Text.ElideRight
                    }
                    Label {
                        text: featRow.modelData.category || ""
                        textFormat: Text.PlainText
                        color: win.subtle
                        font.pixelSize: 12
                    }
                }
                TapHandler {
                    onTapped: { featList.currentIndex = featRow.index; backend.chooseFeat(featRow.modelData) }
                }
            }
            footer: Button {
                visible: step.customFeat
                height: visible ? implicitHeight : 0
                text: qsTr("Use “%1” as the feat").arg(search.text.trim())
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: backend.chooseFeat({ name: search.text.trim() })
            }
        }
        Label {
            Layout.fillWidth: true
            visible: step.featMode && backend.feats.length === 0 && backend.loading.indexOf("feats") < 0
            text: qsTr("The feat list didn't load. Type a feat's name in the search and press Enter to use it.")
            color: win.subtle
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.fillWidth: true
            visible: step.featMode
            spacing: 6
            Label {
                text: qsTr("+1 to")
                color: win.subtle
            }
            Repeater {
                model: step.abilities
                delegate: Pill {
                    required property string modelData
                    objectName: "plusOne-" + modelData
                    text: win.abilityShort(modelData)
                    on: (step.raised[modelData] || 0) > 0
                    available: on || (backend.pointsLeft > 0 && (step.scores[modelData] === undefined || step.scores[modelData] < 20))
                    onClicked: backend.changeAbility(modelData, on ? -1 : 1)
                }
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("if the feat gives one")
                color: win.subtle
                elide: Text.ElideRight
            }
        }
    }
}
