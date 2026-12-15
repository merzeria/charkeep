import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// New spells from the class's list on the wiki, up to the highest level the
// new slots reach.
Item {
    id: step

    property int level: -1
    readonly property int maxLevel: backend.spellMax
    readonly property var chosen: (backend.choices.spells || []).map(function (s) { return s.name })
    readonly property var counts: (backend.plan.reminders || []).filter(function (r) {
        return r.kind === "spells" && r.level === backend.plan.to
    })
    readonly property var shown: {
        const q = search.text.trim().toLowerCase()
        const at = level
        const top = maxLevel
        return backend.spells.filter(function (s) {
            return s.level <= top && (at < 0 || s.level === at) && (q === "" || s.name.toLowerCase().indexOf(q) >= 0)
        })
    }

    function levelName(n) { return n === 0 ? qsTr("Cantrip") : qsTr("Level %1").arg(n) }
    function move(delta) { list.currentIndex = Math.max(0, Math.min(list.count - 1, list.currentIndex + delta)) }
    function choose() { if (list.currentIndex >= 0 && list.currentIndex < shown.length) backend.toggleSpell(shown[list.currentIndex]) }
    function adjust(delta) { level = Math.max(-1, Math.min(maxLevel, level + delta)) }
    function focusSearch() { search.forceActiveFocus() }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        Label {
            Layout.fillWidth: true
            text: qsTr("New spells")
            font.pixelSize: 20
            font.bold: true
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: win.subtle
            text: step.counts.length > 0
                  ? step.counts.map(function (c) { return qsTr("%1: %2 → %3").arg(c.name).arg(c.from).arg(c.to) }).join("   ·   ")
                  : qsTr("Pick any spells learned or added to a spellbook at this level. Prepared casters can skip this.")
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Pill {
                text: qsTr("All")
                on: step.level === -1
                onClicked: step.level = -1
            }
            Repeater {
                model: step.maxLevel + 1
                delegate: Pill {
                    required property int index
                    text: index === 0 ? qsTr("Cantrips") : String(index)
                    on: step.level === index
                    onClicked: step.level = index
                }
            }
            Item { Layout.fillWidth: true }
            Label {
                objectName: "spellCount"
                text: qsTr("%Ln chosen", "", step.chosen.length)
                color: step.chosen.length > 0 ? theme.accent : win.subtle
                font.bold: true
            }
        }

        TextField {
            id: search
            objectName: "spellSearch"
            Layout.fillWidth: true
            placeholderText: qsTr("Search spells")
            Material.roundedScale: theme.radius
            onTextChanged: list.currentIndex = 0
            onAccepted: step.choose()
        }

        ListView {
            id: list
            objectName: "spellList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: step.shown
            delegate: Rectangle {
                id: row
                required property var modelData
                required property int index
                readonly property bool picked: step.chosen.indexOf(modelData.name) >= 0
                width: ListView.view.width
                height: 44
                radius: Math.min(4, theme.radius)
                color: picked ? Qt.alpha(theme.accent, 0.18) : index === list.currentIndex ? theme.colors.selection : "transparent"
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 12
                    Label {
                        Layout.preferredWidth: 18
                        text: row.picked ? "✓" : ""
                        color: theme.accent
                        font.bold: true
                    }
                    Label {
                        Layout.fillWidth: true
                        text: row.modelData.name
                        textFormat: Text.PlainText
                        font.bold: row.picked
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.preferredWidth: 90
                        text: step.levelName(row.modelData.level)
                        color: win.subtle
                        font.pixelSize: 12
                    }
                    Label {
                        Layout.preferredWidth: 110
                        text: row.modelData.school
                        textFormat: Text.PlainText
                        color: win.subtle
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.preferredWidth: 110
                        text: row.modelData.time
                        textFormat: Text.PlainText
                        color: win.subtle
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                }
                TapHandler {
                    onTapped: { list.currentIndex = row.index; backend.toggleSpell(row.modelData) }
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: backend.spells.length === 0
            text: backend.loading.indexOf("spells") >= 0 ? qsTr("Fetching the spell list…") : qsTr("The spell list didn't load.")
            color: win.subtle
        }
    }
}
