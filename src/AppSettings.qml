import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The app's settings: keyboard or mouse, and the keys. A key is changed by
// choosing its action (a click, or Enter) and pressing the new one; one
// that another action already has where this one works is refused, saying
// which.
Item {
    id: page
    objectName: "settingsView"

    readonly property var settings: backend.settings
    property int selected: 0
    // The action whose new key is awaited, or "".
    property string capturing_id: ""
    readonly property bool capturing: capturing_id !== ""
    // What became of the last change: "" or a sentence.
    property string note: ""
    readonly property var actions: settings.actions
    readonly property var row: actions[selected] || ({})

    function move(by) {
        selected = Math.max(0, Math.min(actions.length - 1, selected + by))
        list.positionViewAtIndex(selected, ListView.Contain)
    }
    function choose() { change(row.id) }
    function remove() { if (row.changed) settings.resetKey(row.id) }
    function change(id) {
        note = ""
        capturing_id = id
        catcher.forceActiveFocus()
    }
    function take(key, modifiers, text) {
        if (key === Qt.Key_Escape && modifiers === Qt.NoModifier) {
            capturing_id = ""
            return
        }
        const sequence = settings.sequenceFrom(key, modifiers, text)
        if (sequence === "")
            return      // a modifier on its own: wait for the rest
        const id = capturing_id
        const result = settings.setKey(id, sequence)
        capturing_id = ""
        note = result === "" ? ""
             : result === "fixed" ? qsTr("%1 stays the app's own key: arrows, Enter, Esc, Space, Delete, 1–9 and copy and paste can't be changed.").arg(sequence)
             : qsTr("%1 already does “%2” there. Change that one first.").arg(sequence).arg(actionName(result))
    }

    function actionName(id) {
        return ({
            help: qsTr("Show the keys"), quit: qsTr("Quit"), characters: qsTr("Hide or show the character list"),
            equipment: qsTr("Equipment"), extras: qsTr("Bonuses and traits"), features: qsTr("Features"),
            spells: qsTr("Spells"), party: qsTr("Party"), log: qsTr("Session log"), settings: qsTr("Settings"),
            newCharacter: qsTr("New character"), addFromPdf: qsTr("Add from PDF"), pictures: qsTr("Pictures"),
            longRest: qsTr("Long rest"), makeSheet: qsTr("Printable sheet"), writeSheet: qsTr("Write equipment to the sheet"),
            openSheet: qsTr("Open the sheet"), guide: qsTr("Class guide"), print: qsTr("Printable card, or spell cards"),
            shortRest: qsTr("Short rest"), hp: qsTr("Damage or healing"), xp: qsTr("Give XP"),
            deathSave: qsTr("Roll a death save"), conditions: qsTr("Conditions"),
            add: qsTr("Add to the page"), search: qsTr("Search"), filter: qsTr("Leave out hidden features, or unprepared spells"),
            proficient: qsTr("Proficient with a weapon"), attune: qsTr("Attune to a magic item"),
            prepare: qsTr("Prepare a spell"), rollInitiative: qsTr("Roll initiative"), previousTurn: qsTr("Back a turn"),
            restore: qsTr("Put back a removed log line"), rollAbilities: qsTr("Roll ability scores"),
            hpAverage: qsTr("Level up: average hit points"), hpRoll: qsTr("Level up: roll hit points"),
            featToggle: qsTr("Level up: a feat or ability scores")
        })[id] || id
    }

    // Takes every key while a new one is awaited, before the window's.
    Item {
        id: catcher
        focus: page.capturing
        Keys.onShortcutOverride: function (event) { event.accepted = page.capturing }
        Keys.onPressed: function (event) {
            if (!page.capturing) return
            event.accepted = true
            page.take(event.key, event.modifiers, event.text)
        }
        onActiveFocusChanged: if (!activeFocus) page.capturing_id = ""
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 14

        Label {
            Layout.fillWidth: true
            text: qsTr("Settings")
            font.pixelSize: 28
            font.bold: true
            elide: Text.ElideRight
        }

        // Keyboard or mouse.
        Label {
            text: qsTr("How you use Omasheet")
            font.bold: true
        }
        Flow {
            Layout.fillWidth: true
            spacing: 8
            Pill {
                objectName: "keyboardModePill"
                text: qsTr("Keyboard")
                on: !page.settings.mouseMode
                onClicked: page.settings.mouseMode = false
            }
            Pill {
                objectName: "mouseModePill"
                text: qsTr("Mouse")
                on: page.settings.mouseMode
                onClicked: page.settings.mouseMode = true
            }
        }
        Label {
            Layout.fillWidth: true
            text: page.settings.mouseMode
                  ? qsTr("Buttons say only what they do, and each row in a list has a ⋯ button for what can be done with it. The keys still work.")
                  : qsTr("Buttons show their keys, as do the hints under the lists. Right-click a row for what can be done with it.")
            color: win.subtle
            wrapMode: Text.Wrap
        }

        // The keys.
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 8
            Label {
                Layout.fillWidth: true
                text: qsTr("Keys")
                font.bold: true
            }
            Button {
                objectName: "resetKeysButton"
                text: qsTr("Reset all keys")
                flat: true
                enabled: page.actions.some(function (a) { return a.changed })
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: { page.note = ""; page.settings.resetKeys() }
            }
        }
        Label {
            objectName: "settingsNote"
            Layout.fillWidth: true
            visible: text !== ""
            text: page.capturing ? qsTr("Press the new key for “%1”, or Esc to keep it as it is.").arg(page.actionName(page.capturing_id))
                                 : page.note
            color: page.capturing ? theme.accent : theme.colors.red || theme.accent
            wrapMode: Text.Wrap
        }

        ListView {
            id: list
            objectName: "keyList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: page.actions
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { }

            delegate: Rectangle {
                id: line
                required property var modelData
                required property int index
                width: ListView.view.width - 12
                height: 40
                radius: Math.min(4, theme.radius)
                color: index === page.selected ? theme.colors.selection : "transparent"
                TapHandler { onTapped: page.selected = line.index }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 6
                    spacing: 10
                    Label {
                        Layout.fillWidth: true
                        text: page.actionName(line.modelData.id)
                        elide: Text.ElideRight
                    }
                    Label {
                        visible: line.modelData.changed
                        text: qsTr("was %1").arg(line.modelData.standard)
                        color: win.subtle
                        font.pixelSize: 12
                    }
                    Button {
                        id: keyCap
                        objectName: "keyButton_" + line.modelData.id
                        Layout.preferredWidth: 120
                        text: page.capturing_id === line.modelData.id ? qsTr("Press a key…") : line.modelData.keyText
                        highlighted: page.capturing_id === line.modelData.id
                        Material.roundedScale: theme.radius
                        // A key cap.
                        background: Rectangle {
                            implicitHeight: 30
                            radius: Math.min(4, theme.radius)
                            color: keyCap.highlighted ? theme.accent : "transparent"
                            border.color: keyCap.highlighted ? theme.accent : win.subtle
                        }
                        contentItem: Label {
                            text: keyCap.text
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: keyCap.highlighted ? theme.accentForeground : theme.foreground
                            font.bold: true
                        }
                        focusPolicy: Qt.NoFocus
                        onClicked: { page.selected = line.index; page.change(line.modelData.id) }
                    }
                    Button {
                        Layout.preferredWidth: implicitWidth
                        text: qsTr("Reset")
                        flat: true
                        opacity: line.modelData.changed ? 1 : 0
                        enabled: line.modelData.changed
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: page.settings.resetKey(line.modelData.id)
                    }
                }
            }
        }

        Label {
            visible: !page.settings.mouseMode
            Layout.fillWidth: true
            text: qsTr("Enter changes the highlighted key · Delete puts it back as it was")
            color: win.subtle
            font.pixelSize: 12
            elide: Text.ElideRight
        }
    }
}
