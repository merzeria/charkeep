import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// A new class that brings a skill (a bard any, a ranger or rogue one of its
// own): which one. Skills the character already has are shown, but can't be
// picked again.
Item {
    id: step

    // Read again whenever the level-up moves on.
    readonly property var options: backend.steps.length > 0 ? backend.levelSkillOptions() : []
    // The chosen skill, or else the first the character doesn't have.
    property int highlighted: {
        const at = options.findIndex(function (o) { return o.chosen })
        return Math.max(0, at >= 0 ? at : options.findIndex(function (o) { return !o.has }))
    }

    function move(delta) {
        highlighted = Math.max(0, Math.min(options.length - 1, highlighted + delta))
        list.positionViewAtIndex(highlighted, ListView.Contain)
    }
    function choose() { if (options[highlighted]) backend.chooseLevelSkill(options[highlighted].key) }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: qsTr("Which skill does %1 bring?").arg(win.className(backend.levelClass))
            font.pixelSize: 20
            font.bold: true
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: win.subtle
            text: qsTr("Taking up the class gives proficiency in one of these skills.")
        }

        ListView {
            id: list
            objectName: "skillList"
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
                        text: win.skillName(row.modelData.key)
                        font.bold: row.modelData.chosen
                        color: row.modelData.has ? win.subtle : Material.foreground
                        elide: Text.ElideRight
                    }
                    Label {
                        visible: row.modelData.has
                        text: qsTr("Already proficient")
                        color: win.subtle
                        font.pixelSize: 12
                    }
                }
            }
        }
    }
}
