import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The subclass: from the wiki's list, looked up by name, or from a link to
// its page on wikidot, dandwiki or the D&D 5e Wiki on Fandom. Its features arrive with their levels.
Item {
    id: step

    readonly property var chosen: backend.choices.subclass || ({})
    readonly property int subclassLevel: backend.plan.subclassLevel || 0
    readonly property bool late: subclassLevel <= (backend.plan.from || 0)
    readonly property string query: search.text.trim()
    readonly property bool isLink: query.indexOf("/") >= 0
    readonly property var shown: {
        const q = query.toLowerCase()
        if (isLink) return []
        return backend.subclasses.filter(function (s) { return q === "" || s.name.toLowerCase().indexOf(q) >= 0 })
    }

    function move(delta) { list.currentIndex = Math.max(0, Math.min(list.count - 1, list.currentIndex + delta)) }
    function choose() {
        if (list.currentIndex >= 0 && list.currentIndex < shown.length) backend.chooseSubclass(shown[list.currentIndex].url)
        else if (query !== "") backend.chooseSubclass(query)
    }
    function focusSearch() { search.forceActiveFocus() }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: step.late ? qsTr("Which subclass does %1 have?").arg(backend.character.name || "")
                            : qsTr("Choose %1's subclass").arg(backend.character.name || "")
            textFormat: Text.PlainText
            font.pixelSize: 20
            font.bold: true
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: win.subtle
            text: step.late
                  ? qsTr("It was chosen at level %1, before Character Keeper knew it. Tell it once, and its features arrive at the right levels from now on.").arg(step.subclassLevel)
                  : qsTr("Pick from the wikis' list, type a name to look it up, or paste a link to its page on dnd5e.wikidot.com, dnd2024.wikidot.com, dandwiki.com or dnd-5e.fandom.com.")
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 20

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 3
                Layout.fillHeight: true
                spacing: 6

                TextField {
                    id: search
                    objectName: "subclassSearch"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Search, or paste a link")
                    Material.roundedScale: theme.radius
                    onTextChanged: list.currentIndex = 0
                    onAccepted: step.choose()
                }
                ListView {
                    id: list
                    objectName: "subclassList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 2
                    model: step.shown
                    delegate: Rectangle {
                        id: row
                        required property var modelData
                        required property int index
                        readonly property bool picked: step.chosen.name === modelData.name
                        width: ListView.view.width
                        height: 40
                        radius: Math.min(4, theme.radius)
                        color: picked ? Qt.alpha(theme.accent, 0.18) : index === list.currentIndex ? theme.colors.selection : "transparent"
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            Label {
                                Layout.fillWidth: true
                                text: (row.picked ? "✓ " : "") + row.modelData.name
                                textFormat: Text.PlainText
                                font.bold: row.picked
                                elide: Text.ElideRight
                            }
                            Label {
                                text: row.modelData.ua ? qsTr("Playtest") : row.modelData.rules
                                color: win.subtle
                                font.pixelSize: 12
                            }
                        }
                        TapHandler {
                            onTapped: { list.currentIndex = row.index; backend.chooseSubclass(row.modelData.url) }
                        }
                    }
                    footer: Button {
                        objectName: "lookUp"
                        visible: step.query !== ""
                        height: visible ? implicitHeight : 0
                        text: step.isLink ? qsTr("Read the subclass from this link") : qsTr("Look up “%1” on the wikis").arg(step.query)
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.chooseSubclass(step.query)
                    }
                }
            }

            // The subclass chosen, and what it brings when.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredWidth: 2
                Layout.fillHeight: true
                radius: theme.radius
                color: win.surface

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 6
                    visible: step.chosen.name !== undefined

                    Label {
                        objectName: "chosenSubclass"
                        Layout.fillWidth: true
                        text: step.chosen.name || ""
                        textFormat: Text.PlainText
                        font.pixelSize: 18
                        font.bold: true
                        wrapMode: Text.Wrap
                    }
                    Label {
                        Layout.fillWidth: true
                        text: (step.chosen.homebrew ? qsTr("Homebrew") + " · " : "") + (step.chosen.url || "").replace(/^https:\/\//, "")
                        textFormat: Text.PlainText
                        color: win.subtle
                        font.pixelSize: 12
                        elide: Text.ElideMiddle
                    }
                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.topMargin: 6
                        clip: true
                        model: step.chosen.features || []
                        delegate: RowLayout {
                            id: feature
                            required property var modelData
                            readonly property bool now: modelData.level > (backend.plan.from || 0) && modelData.level <= (backend.plan.to || 0)
                            width: ListView.view.width
                            spacing: 10
                            opacity: modelData.level > (backend.plan.to || 0) ? 0.55 : 1
                            Label {
                                Layout.preferredWidth: 30
                                text: feature.modelData.level
                                color: feature.now ? theme.accent : win.subtle
                                font.bold: true
                            }
                            Label {
                                Layout.fillWidth: true
                                text: feature.modelData.name + (feature.now ? "  " + qsTr("new") : "")
                                textFormat: Text.PlainText
                                font.bold: feature.now
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
                Label {
                    anchors.centerIn: parent
                    width: parent.width - 40
                    visible: step.chosen.name === undefined
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: backend.loading.indexOf("features") >= 0 ? qsTr("Looking it up…") : qsTr("Its features show here.")
                    color: win.subtle
                }
            }
        }
    }
}
