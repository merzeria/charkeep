import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Weapon Mastery (2024 rules): the weapons this level lets the character
// master, out of those they're trained with. Ones already mastered are shown,
// but can't be chosen again.
Item {
    id: step

    // Read again whenever the level-up moves on or a weapon is picked.
    readonly property var options: backend.steps.length > 0 ? backend.levelMasteryOptions() : []
    readonly property int count: backend.steps.length > 0 ? backend.levelMasteryCount() : 0
    readonly property int picked: options.filter(function (o) { return o.chosen }).length
    property int highlighted: Math.max(0, options.findIndex(function (o) { return !o.has }))

    function move(delta) {
        highlighted = Math.max(0, Math.min(options.length - 1, highlighted + delta))
        list.positionViewAtIndex(highlighted, ListView.Contain)
    }
    function choose() {
        const o = options[highlighted]
        if (o && !o.has)
            backend.toggleLevelMastery(o.weapon)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: qsTr("%Ln new weapon masteries", "", step.count)
            font.pixelSize: 20
            font.bold: true
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: win.subtle
            text: qsTr("Chosen %1 of %2. A mastered weapon uses its property whenever you attack with it.")
                      .arg(step.picked).arg(step.count)
        }

        ListView {
            id: list
            objectName: "masteryList"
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
                ToolTip.visible: hover.hovered && row.modelData.text !== undefined
                ToolTip.text: row.modelData.text || ""
                ToolTip.delay: 500
                HoverHandler { id: hover }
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
                        text: row.modelData.weapon
                        font.bold: row.modelData.chosen
                        color: row.modelData.has ? win.subtle : Material.foreground
                        elide: Text.ElideRight
                    }
                    Label {
                        text: row.modelData.has ? qsTr("Already mastered") : row.modelData.mastery
                        color: row.modelData.has ? win.subtle : theme.accent
                        font.pixelSize: 12
                    }
                }
            }
        }
    }
}
