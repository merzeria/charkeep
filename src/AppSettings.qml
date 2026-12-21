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
    // The backups list is open, or a new folder waits to be confirmed.
    readonly property bool asking: backupsPopup.opened

    function when(ms) {
        void translator.language
        return Qt.locale().toString(new Date(ms), Locale.ShortFormat)
    }
    function reasonText(reason) {
        return ({
            start: qsTr("When Character Keeper opened"), auto: qsTr("While Character Keeper was open"), manual: qsTr("Made by you"),
            levelUp: qsTr("Before a level-up"), beforeRestore: qsTr("Before a backup was put back"),
            move: qsTr("Before moving to another folder"), phoneSync: qsTr("Before syncing with a phone")
        })[reason] || reason
    }
    function dataNoteText(n) {
        switch (n.kind || "") {
        case "backedUp": return qsTr("Backed up.")
        case "unchanged": return qsTr("Nothing has changed since the last backup, so that one has it all.")
        case "nothing": return qsTr("There's nothing to back up yet.")
        case "restored": return qsTr("The backup from %1 is back. What you had just before is the newest backup, if you want it again.").arg(when(n.when))
        case "same": return qsTr("Your characters are already kept there.")
        case "inside": return qsTr("That folder is inside the one your characters are in now. Choose one outside it.")
        case "moving": return qsTr("Starting again on %1…").arg(n.path)
        case "failed":
            switch (n.code) {
            case "no-folder": return qsTr("The folder couldn't be made. Is it somewhere you can write to?")
            case "backup-copy": return qsTr("A file couldn't be copied into the backup, so none was made. Is the disk full?")
            case "backup-damaged": return qsTr("That backup has been changed since it was made, so nothing was put back.")
            case "no-backup": return qsTr("That backup is gone.")
            case "restore-write": return qsTr("A file couldn't be written back. What you had is in the newest backup.")
            case "move-copy": return qsTr("Copying to the new folder stopped partway, so Character Keeper stays where it is. Nothing was changed here.")
            }
            return qsTr("That didn't work.")
        }
        return ""
    }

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
            openSheet: qsTr("Open the sheet"), share: qsTr("Share the character"), guide: qsTr("Class guide"), print: qsTr("Printable card, or spell cards"),
            shortRest: qsTr("Short rest"), hp: qsTr("Damage or healing"), xp: qsTr("Give XP"),
            deathSave: qsTr("Roll a death save"), conditions: qsTr("Conditions"),
            add: qsTr("Add to the page"), search: qsTr("Search"), filter: qsTr("Leave out hidden features, or unprepared spells"),
            proficient: qsTr("Proficient with a weapon"), attune: qsTr("Attune to a magic item"),
            prepare: qsTr("Prepare a spell"), rollInitiative: qsTr("Roll initiative"), previousTurn: qsTr("Back a turn"),
            groupRoll: qsTr("A roll for the whole party or the monsters"), concentration: qsTr("What they're concentrating on"),
            reference: qsTr("The rules: conditions, cover, DCs and more"),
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
            text: qsTr("How you use Character Keeper")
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

        // New versions.
        Switch {
            objectName: "updatesSwitch"
            visible: backend.updates.current !== ""
            Layout.leftMargin: -6
            text: qsTr("Say when a new version of Character Keeper is out")
            checked: backend.updates.enabled
            focusPolicy: Qt.NoFocus
            onToggled: backend.updates.enabled = checked
        }
        Label {
            visible: backend.updates.current !== ""
            Layout.fillWidth: true
            Layout.topMargin: -10
            text: qsTr("This is version %1. Once a day Character Keeper asks GitHub which version is newest; nothing about you or your characters is sent, and nothing is installed without you.").arg(backend.updates.current)
            color: win.subtle
            wrapMode: Text.Wrap
        }

        // Where the characters are kept, and their backups.
        Label {
            Layout.topMargin: 8
            text: qsTr("Your characters")
            font.bold: true
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                objectName: "dataFolderLabel"
                Layout.fillWidth: true
                text: backend.dataFolder
                elide: Text.ElideMiddle
            }
            Button {
                text: qsTr("Open folder")
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: backend.openDataFolder()
            }
            Button {
                objectName: "changeFolderButton"
                visible: !backend.dataFolderFixed && !backend.sample
                text: qsTr("Change…")
                flat: true
                enabled: !backend.pendingFolder.path
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: { backend.dismissDataNote(); backend.chooseDataFolder() }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: !backend.pendingFolder.path
            text: Qt.platform.os === "linux" && !backend.dataFolderIsDefault
                  ? qsTr("Programs that read Documents/CharKeep, such as the Omarchy bar panel, don't see the characters here.")
                  : qsTr("Choose a folder OneDrive, Dropbox or another cloud service keeps, and your characters are kept safe there and are on your other computers too.")
            color: win.subtle
            wrapMode: Text.Wrap
        }
        // A new folder, waiting to be confirmed.
        Rectangle {
            objectName: "folderConfirm"
            Layout.fillWidth: true
            visible: !!backend.pendingFolder.path
            implicitHeight: confirmColumn.implicitHeight + 24
            radius: Math.min(4, theme.radius)
            color: theme.colors.selection || win.surface
            ColumnLayout {
                id: confirmColumn
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: backend.pendingFolder.mode === "use"
                          ? qsTr("%1 already has characters (%2). Use those? Nothing is copied, and the folder yours are in now is left as it is. Character Keeper starts again to open them.")
                                .arg(backend.pendingFolder.path || "").arg(backend.pendingFolder.characters || 0)
                          : qsTr("Copy your characters, their pictures, sheets and backups to %1 and keep them there from now on? The folder they're in now is left as it is. Character Keeper starts again to open them.")
                                .arg(backend.pendingFolder.path || "")
                }
                RowLayout {
                    spacing: 8
                    Button {
                        id: confirmFolder
                        objectName: "confirmFolderButton"
                        text: backend.pendingFolder.mode === "use" ? qsTr("Use those") : qsTr("Copy and use it")
                        highlighted: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.confirmDataFolder()
                        contentItem: Label {
                            text: confirmFolder.text
                            font: confirmFolder.font
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                    Button {
                        text: qsTr("Cancel")
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.cancelDataFolder()
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                objectName: "backupsLabel"
                Layout.fillWidth: true
                text: backend.backups.length === 0
                      ? qsTr("No backups yet. Character Keeper makes one each time it opens, and every two hours while it's open, whenever something changed.")
                      : qsTr("Last backup %1 · %2 kept").arg(page.when(backend.backups[0].when)).arg(backend.backups.length)
                color: win.subtle
                wrapMode: Text.Wrap
            }
            Button {
                objectName: "backUpButton"
                text: qsTr("Back up now")
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: backend.backUpNow()
            }
            Button {
                objectName: "restoreButton"
                text: qsTr("Restore…")
                flat: true
                enabled: backend.backups.length > 0
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: { backend.dismissDataNote(); backupsPopup.open() }
            }
        }
        Label {
            objectName: "dataNote"
            Layout.fillWidth: true
            visible: text !== ""
            text: page.dataNoteText(backend.dataNote)
            color: backend.dataNote.kind === "failed" || backend.dataNote.kind === "inside" ? (theme.colors.red || theme.accent) : theme.accent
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

    // The backups, newest first; one is put back after a second click.
    Popup {
        id: backupsPopup
        objectName: "backupsPopup"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(560, (parent ? parent.width : 600) - 40)
        height: Math.min(480, (parent ? parent.height : 500) - 40)
        modal: true
        focus: true
        padding: 16
        property string confirming: ""
        onOpened: { confirming = ""; backupList.currentIndex = 0; backupList.forceActiveFocus() }
        // The page's own background, so the highlighted backup stands out.
        background: Rectangle {
            radius: theme.radius
            color: theme.background
            border.color: win.subtle
        }
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label {
                text: qsTr("Put a backup back")
                font.pixelSize: 20
                font.bold: true
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Everything is as it was then: the characters, the session log, the fight, sheets and pictures. What you have now is backed up first, so you can come back to it.")
                color: win.subtle
                wrapMode: Text.Wrap
            }
            ListView {
                id: backupList
                objectName: "backupList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2
                model: backend.backups
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { }
                Keys.onUpPressed: { backupsPopup.confirming = ""; decrementCurrentIndex() }
                Keys.onDownPressed: { backupsPopup.confirming = ""; incrementCurrentIndex() }
                Keys.onReturnPressed: backupsPopup.pick(currentIndex)
                Keys.onEnterPressed: backupsPopup.pick(currentIndex)
                delegate: Rectangle {
                    id: backupRow
                    required property var modelData
                    required property int index
                    readonly property bool asking: backupsPopup.confirming === modelData.name
                    width: ListView.view.width - 12
                    height: 52
                    radius: Math.min(4, theme.radius)
                    color: index === backupList.currentIndex ? theme.colors.selection : "transparent"
                    TapHandler { onTapped: { backupList.currentIndex = backupRow.index; backupsPopup.pick(backupRow.index) } }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 10
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                Layout.fillWidth: true
                                text: page.when(backupRow.modelData.when)
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("%1 · %Ln characters", "", backupRow.modelData.characters).arg(page.reasonText(backupRow.modelData.reason))
                                color: win.subtle
                                font.pixelSize: 12
                                elide: Text.ElideRight
                            }
                        }
                        Button {
                            id: restoreThis
                            objectName: "restoreThis_" + backupRow.index
                            text: backupRow.asking ? qsTr("Put it back") : qsTr("Restore")
                            highlighted: backupRow.asking
                            flat: !backupRow.asking
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            contentItem: Label {
                                text: restoreThis.text
                                font: restoreThis.font
                                color: backupRow.asking ? theme.accentForeground : theme.foreground
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                            onClicked: { backupList.currentIndex = backupRow.index; backupsPopup.pick(backupRow.index) }
                        }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                text: backupsPopup.confirming !== ""
                      ? (win.mouseMode ? qsTr("Click “Put it back” to restore it.") : qsTr("Enter again puts it back · Esc closes"))
                      : (win.mouseMode ? "" : qsTr("Enter restores the highlighted backup · Esc closes"))
                visible: text !== ""
                color: backupsPopup.confirming !== "" ? theme.accent : win.subtle
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
        }
        // The first choice asks; the same one again puts it back.
        function pick(i) {
            const b = backend.backups[i]
            if (!b) return
            if (confirming === b.name) {
                confirming = ""
                close()
                backend.restoreBackup(b.name)
            } else {
                confirming = b.name
            }
        }
    }
}
