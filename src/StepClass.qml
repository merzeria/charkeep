import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Which class gains the levels: one the character has, or a new one, which
// is multiclassing. A new class wants 13 in its abilities, and in those of
// the classes the character already has; short of that it's a warning, as
// tables bend the rule.
Item {
    id: step

    // Read again whenever the level-up moves on.
    readonly property var options: backend.steps.length > 0 ? backend.levelClassOptions() : []
    readonly property var current: options.find(function (o) { return o.chosen }) || ({})
    property int highlighted: Math.max(0, options.findIndex(function (o) { return o.chosen }))

    function move(delta) {
        highlighted = Math.max(0, Math.min(options.length - 1, highlighted + delta))
        list.positionViewAtIndex(highlighted, ListView.Contain)
    }
    function choose() { if (options[highlighted]) backend.chooseLevelClass(options[highlighted].name) }
    function needs(o) {
        return (o.missing || []).map(function (a) { return win.abilityName(a) }).join(", ")
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: qsTr("Which class gains the level?")
            font.pixelSize: 20
            font.bold: true
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: win.subtle
            text: qsTr("Usually the one the character has. Another class is multiclassing: it starts at level 1 with the class's hit die and only some of its proficiencies, and its features, subclass and spells follow its own level.")
        }

        ListView {
            id: list
            objectName: "classList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: step.options
            delegate: Rectangle {
                id: row
                required property var modelData
                required property int index
                width: ListView.view.width
                implicitHeight: rowLayout.implicitHeight + 14
                radius: Math.min(4, theme.radius)
                color: index === step.highlighted ? theme.colors.selection : "transparent"
                TapHandler { onTapped: { step.highlighted = row.index; step.choose() } }
                RowLayout {
                    id: rowLayout
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 10
                    Label {
                        text: row.modelData.chosen ? "✓" : ""
                        Layout.preferredWidth: 14
                        color: theme.accent
                        font.bold: true
                    }
                    Label {
                        Layout.fillWidth: true
                        text: row.modelData.name
                        textFormat: Text.PlainText
                        font.bold: row.modelData.chosen || row.modelData.own
                        elide: Text.ElideRight
                    }
                    Label {
                        visible: (row.modelData.missing || []).length > 0
                        text: qsTr("Needs 13 %1").arg(step.needs(row.modelData))
                        color: theme.colors.yellow
                        font.pixelSize: 12
                    }
                    Label {
                        text: row.modelData.own ? qsTr("Level %1 → %2").arg(row.modelData.level).arg(row.modelData.level + Math.max(1, (backend.plan.to || 0) - (backend.plan.from || 0)))
                                                : qsTr("New class")
                        color: win.subtle
                        font.pixelSize: 12
                    }
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: backend.loading.indexOf("plan") >= 0
            color: win.subtle
            text: qsTr("Reading what %1 brings…").arg(step.current.name || "")
        }
    }
}
