import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The party at a glance, and the fight: everyone in initiative order with
// their hit points, armour class and conditions; whose turn it is and the
// round. A character's hit points and conditions are their own, so the
// overview, the sheet and the bar plugin follow what happens here.
Item {
    id: party
    objectName: "partyView"

    readonly property var encounter: backend.encounter
    readonly property var rows: encounter.rows
    readonly property bool fighting: encounter.round > 0
    property int selected: 0
    readonly property var chosen: selected >= 0 && selected < rows.length ? rows[selected] : null
    // The row whose initiative is being typed, by key.
    property string editing: ""
    readonly property bool asking: monsterPicker.opened || conditionDialog.opened || endDialog.opened || groupDialog.opened
    readonly property var missing: {
        const inFight = rows.filter(function (r) { return r.kind === "pc" }).map(function (r) { return r.id })
        return backend.characters.filter(function (c) { return inFight.indexOf(c.id) < 0 })
    }
    readonly property var current: {
        for (const r of rows) if (r.current) return r
        return null
    }

    // The whole party joins when the page is first opened; monsters' stat
    // blocks are fetched while it's shown.
    onVisibleChanged: {
        if (visible && rows.length === 0 && backend.characters.length > 0) encounter.addParty()
        if (visible) encounter.loadBlocks()
    }
    Connections {
        target: party.encounter
        function onChanged() { if (party.visible) party.encounter.loadBlocks() }
    }
    function openGroupRoll() { groupDialog.open() }
    function focusConcentration() { if (chosen) detailsPanel.focusConcentration() }
    Component.onCompleted: if (visible && rows.length === 0 && backend.characters.length > 0) encounter.addParty()

    function move(by) {
        if (rows.length === 0) return
        selected = Math.max(0, Math.min(rows.length - 1, selected + by))
        list.positionViewAtIndex(selected, ListView.Contain)
    }
    // The window's Enter.
    function choose() { editInitiative() }
    function nextTurn() {
        if (fighting) encounter.next()
        else encounter.start()
        followTurn()
    }
    function previousTurn() {
        encounter.previous()
        followTurn()
    }
    function followTurn() {
        for (let i = 0; i < rows.length; i++)
            if (rows[i].current) { selected = i; list.positionViewAtIndex(i, ListView.Contain) }
    }
    function addMonsters() {
        monsterPicker.rules = backend.character.rules === "2024" ? "2024" : "2014"
        monsterPicker.open()
    }
    function editInitiative() {
        if (chosen) editing = chosen.key
    }
    // After a roll is typed, on to the next one without an initiative, so
    // the table can call out their rolls one after another.
    function initiativeDone(key, text) {
        encounter.setInitiative(key, text)
        editing = ""
        for (let i = 0; i < rows.length; i++) {
            if (rows[i].init === null || rows[i].init === undefined) {
                selected = i
                editing = rows[i].key
                return
            }
        }
        for (let i = 0; i < rows.length; i++)
            if (rows[i].key === key) selected = i
        list.forceActiveFocus()
    }
    // Back to the list when a popup closes, unless a field already has the
    // keyboard: a popup's closing animation ends after the next key may
    // have opened one.
    function refocus() {
        if (editing === "" && !hpField.activeFocus) list.forceActiveFocus()
    }
    function focusHp() { if (chosen) hpField.forceActiveFocus() }
    function openConditions() {
        if (!chosen) return
        conditionDialog.key = chosen.key
        conditionDialog.choice = 0
        conditionDialog.open()
    }
    function removeChosen() {
        if (!chosen) return
        encounter.remove(chosen.key)
        selected = Math.min(selected, rows.length - 1)
    }
    // The highlighted one's menu: the ⋯ button or a right-click.
    function rowActions() {
        if (!chosen) return []
        const out = [{ text: qsTr("Type the initiative") + win.fixedHint("Enter"), run: editInitiative },
                     { text: qsTr("Damage or healing") + win.hint("hp"), run: focusHp },
                     { text: qsTr("Conditions") + win.hint("conditions"), run: openConditions }]
        out.push({ text: qsTr("Concentrating on") + win.hint("concentration"), run: focusConcentration })
        if (chosen.kind === "pc") out.push({ text: qsTr("Open their page"), run: openChosen })
        out.push({ text: qsTr("Take them out of the fight") + win.fixedHint("Del"), run: removeChosen })
        return out
    }
    function openChosen() {
        if (!chosen || chosen.kind !== "pc") return
        backend.selectId(chosen.id)
        win.mode = "overview"
    }
    function hpText(hp) {
        if (!hp || !(hp.max > 0)) return "—"
        return qsTr("%1 / %2").arg(hp.current).arg(hp.max) + (hp.temp > 0 ? " " + qsTr("+%1 temp").arg(hp.temp) : "")
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 14

        // Title, the round, and what to do next.
        GridLayout {
            id: partyTop
            Layout.fillWidth: true
            columns: width >= topButtons.rowWidth + 360 ? 2 : 1
            rowSpacing: 8
            columnSpacing: 16

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    text: qsTr("Party")
                    font.pixelSize: 28
                    font.bold: true
                }
                Label {
                    objectName: "roundLabel"
                    Layout.fillWidth: true
                    text: party.fighting
                          ? (party.current ? qsTr("Round %1 · %2's turn").arg(encounter.round).arg(party.current.name)
                                           : qsTr("Round %1").arg(encounter.round))
                          : party.rows.length === 0 ? qsTr("Nobody here yet")
                          : (win.mouseMode ? qsTr("No fight yet: click each one's initiative to type their roll, or let Roll initiative roll the rest.") : qsTr("No fight yet: type each player's initiative roll, or let %1 roll the rest.").arg(win.k("rollInitiative")))
                    textFormat: Text.PlainText
                    color: win.subtle
                    wrapMode: Text.Wrap
                }
            }
            Flow {
                id: topButtons
                // As wide as the buttons in one row.
                readonly property real rowWidth: {
                    let w = 0, n = 0
                    for (const c of children) if (c.visible) { w += c.implicitWidth; n++ }
                    return w + Math.max(0, n - 1) * spacing
                }
                Layout.fillWidth: partyTop.columns === 1
                Layout.preferredWidth: partyTop.columns === 1 ? -1 : rowWidth
                Layout.alignment: Qt.AlignVCenter
                spacing: 8
                Button {
                    objectName: "addMonstersButton"
                    text: (qsTr("Add monsters") + win.hint("add"))
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: party.addMonsters()
                }
                Button {
                    visible: party.missing.length > 0
                    text: qsTr("Add the party")
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: encounter.addParty()
                }
                Button {
                    visible: party.rows.some(function (r) { return r.init === null || r.init === undefined })
                    text: (qsTr("Roll initiative") + win.hint("rollInitiative"))
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: encounter.rollInitiative()
                }
                Button {
                    objectName: "groupRollButton"
                    visible: party.rows.length > 0
                    text: (qsTr("Group roll") + win.hint("groupRoll"))
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: groupDialog.open()
                }
                Button {
                    visible: party.fighting
                    text: qsTr("End the fight")
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: endDialog.open()
                }
                Button {
                    id: turnButton
                    objectName: "turnButton"
                    enabled: party.rows.length > 0
                    text: party.fighting ? (qsTr("Next turn") + win.fixedHint("Space")) : (qsTr("Start the fight") + win.fixedHint("Space"))
                    highlighted: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: party.nextTurn()
                    contentItem: Label {
                        text: turnButton.text
                        color: theme.accentForeground
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }

        // The list, and beside it (below it, in a narrow window) the
        // highlighted one's details.
        GridLayout {
            id: middle
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: width >= 820 ? 2 : 1
            columnSpacing: 14
            rowSpacing: 10

        ListView {
            id: list
            objectName: "partyList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 160
            clip: true
            spacing: 6
            model: party.rows
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { }

            delegate: Rectangle {
                id: entry
                required property var modelData
                required property int index
                readonly property var r: modelData
                readonly property bool monster: r.kind === "monster"
                readonly property var hp: r.hp || {}
                readonly property real share: hp.max > 0 ? Math.max(0, Math.min(1, hp.current / hp.max)) : 0
                width: ListView.view.width - 12
                height: Math.max(64, entryRow.implicitHeight + 20)
                radius: theme.radius
                color: r.current ? Qt.alpha(theme.accent, 0.14) : win.surface
                border.color: index === party.selected ? theme.accent : "transparent"
                border.width: 2
                opacity: entry.r.down && entry.monster ? 0.5 : 1

                TapHandler {
                    onTapped: party.selected = entry.index
                    onDoubleTapped: { party.selected = entry.index; party.openChosen() }
                }
                TapHandler { acceptedButtons: Qt.RightButton; onTapped: fighterMenu.open(true) }
                RowMenu {
                    id: fighterMenu
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.rightMargin: 6
                    onOpening: party.selected = entry.index
                    actions: party.rowActions
                }

                // Whose turn it is.
                Rectangle {
                    visible: entry.r.current
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.margins: 6
                    width: 4
                    radius: 2
                    color: theme.accent
                }

                RowLayout {
                    id: entryRow
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 14 + fighterMenu.width
                    spacing: 14

                    // Initiative: a click or Enter types it.
                    Item {
                        Layout.preferredWidth: 56
                        Layout.preferredHeight: 44
                        Label {
                            anchors.centerIn: parent
                            visible: party.editing !== entry.r.key
                            text: entry.r.init === null || entry.r.init === undefined ? "—" : entry.r.init
                            font.pixelSize: 24
                            font.bold: true
                            color: entry.r.init === null || entry.r.init === undefined ? win.subtle : theme.foreground
                        }
                        MouseArea {
                            anchors.fill: parent
                            visible: party.editing !== entry.r.key
                            cursorShape: Qt.PointingHandCursor
                            onClicked: { party.selected = entry.index; party.editing = entry.r.key }
                        }
                        TextField {
                            id: initInput
                            objectName: "initiativeField"
                            anchors.fill: parent
                            visible: party.editing === entry.r.key
                            horizontalAlignment: Text.AlignHCenter
                            font.pixelSize: 18
                            validator: RegularExpressionValidator { regularExpression: /^-?\d{0,2}$/ }
                            Material.roundedScale: theme.radius
                            onVisibleChanged: if (visible) { text = entry.r.init === null || entry.r.init === undefined ? "" : String(entry.r.init); forceActiveFocus(); selectAll() }
                            Keys.onReturnPressed: party.initiativeDone(entry.r.key, text)
                            Keys.onEnterPressed: party.initiativeDone(entry.r.key, text)
                            Keys.onEscapePressed: { party.editing = ""; list.forceActiveFocus() }
                            onActiveFocusChanged: if (!activeFocus && party.editing === entry.r.key) party.editing = ""
                        }
                    }

                    Portrait {
                        size: 40
                        name: entry.r.name || ""
                        source: entry.r.token || ""
                        tint: entry.monster ? theme.colors.red || theme.accent : theme.accent
                    }

                    // Who, and what's on them.
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 120
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label {
                                text: entry.r.name || ""
                                textFormat: Text.PlainText
                                font.bold: true
                                font.pixelSize: 16
                                elide: Text.ElideRight
                                Layout.maximumWidth: entryRow.width * 0.4
                            }
                            Label {
                                Layout.fillWidth: true
                                text: [entry.r.line || "", entry.r.passive !== undefined && entry.r.passive !== null ? qsTr("Passive %1").arg(entry.r.passive) : ""]
                                      .filter(function (s) { return s !== "" }).join(" · ")
                                textFormat: Text.PlainText
                                color: win.subtle
                                elide: Text.ElideRight
                            }
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 6
                            visible: children.length > 1 || (entry.r.conditions || []).length > 0 || entry.r.down || entry.r.exhaustion > 0
                            Label {
                                visible: entry.r.down
                                text: entry.monster ? qsTr("Down")
                                      : qsTr("Down · saves %1 ✓ %2 ✗").arg((entry.r.deathSaves || {}).success || 0).arg((entry.r.deathSaves || {}).fail || 0)
                                color: theme.colors.red || theme.accent
                                font.bold: true
                                font.pixelSize: 12
                            }
                            Repeater {
                                model: entry.r.conditions || []
                                Rectangle {
                                    required property var modelData
                                    implicitWidth: chip.implicitWidth + 14
                                    implicitHeight: chip.implicitHeight + 6
                                    radius: Math.min(4, theme.radius)
                                    color: "transparent"
                                    border.color: theme.colors.selection
                                    Label {
                                        id: chip
                                        anchors.centerIn: parent
                                        text: modelData
                                        textFormat: Text.PlainText
                                        font.pixelSize: 12
                                    }
                                }
                            }
                            Label {
                                visible: entry.r.exhaustion > 0
                                text: qsTr("Exhaustion %1").arg(entry.r.exhaustion || 0)
                                font.pixelSize: 12
                                color: win.subtle
                            }
                        }
                    }

                    // Hit points.
                    ColumnLayout {
                        Layout.preferredWidth: entryRow.width > 640 ? 170 : 100
                        spacing: 4
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignRight
                            text: party.hpText(entry.hp)
                            font.bold: true
                            color: entry.hp.max > 0 && entry.hp.current <= entry.hp.max / 4 ? (theme.colors.red || theme.foreground) : theme.foreground
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 6
                            radius: 3
                            color: theme.colors.selection
                            Rectangle {
                                width: parent.width * entry.share
                                height: parent.height
                                radius: 3
                                color: entry.share <= 0.25 ? (theme.colors.red || theme.accent) : theme.accent
                            }
                        }
                    }

                    // Armour class.
                    ColumnLayout {
                        Layout.preferredWidth: 44
                        spacing: 0
                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: entry.r.ac === null || entry.r.ac === undefined ? "—" : entry.r.ac
                            font.pixelSize: 18
                            font.bold: true
                        }
                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: qsTr("AC")
                            color: win.subtle
                            font.pixelSize: 11
                        }
                    }
                }
            }

            Label {
                anchors.centerIn: parent
                width: Math.min(parent.width - 40, 460)
                visible: list.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: (win.mouseMode ? qsTr("Add characters from the menu, and monsters with Add monsters.") : qsTr("Add characters with %1 or %2, and monsters with %3.").arg(win.k("newCharacter")).arg(win.k("addFromPdf")).arg(win.k("add")))
                color: win.subtle
            }
        }

        PartyDetails {
            id: detailsPanel
            r: party.chosen
            visible: party.rows.length > 0
            Layout.fillHeight: middle.columns === 2
            Layout.fillWidth: middle.columns === 1
            Layout.preferredWidth: middle.columns === 2 ? Math.min(380, middle.width * 0.42) : -1
            Layout.preferredHeight: middle.columns === 2 ? -1 : Math.max(180, party.height * 0.36)
        }
        }

        // After damage: a concentration save to make, or concentration lost.
        RowLayout {
            Layout.fillWidth: true
            visible: encounter.notice !== ""
            spacing: 8
            Label {
                objectName: "partyNotice"
                Layout.fillWidth: true
                text: encounter.notice
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                font.bold: true
                color: theme.accent
            }
            Button {
                text: qsTr("OK")
                flat: true
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: encounter.clearNotice()
            }
        }

        // Hit points for whoever is highlighted, as the overview takes them.
        GridLayout {
            Layout.fillWidth: true
            columns: width >= 760 ? 2 : 1
            columnSpacing: 12
            rowSpacing: 4
            visible: party.rows.length > 0
            TextField {
                id: hpField
                objectName: "partyHpField"
                Layout.fillWidth: true
                Layout.minimumWidth: 260
                Layout.preferredWidth: 420
                Layout.maximumWidth: 420
                enabled: !!party.chosen
                placeholderText: party.chosen ? (qsTr("Damage or healing for %1") + win.hint("hp")).arg(party.chosen.name) : ""
                Material.roundedScale: theme.radius
                Keys.onReturnPressed: { if (party.chosen && encounter.changeHp(party.chosen.key, text)) text = ""; }
                Keys.onEnterPressed: { if (party.chosen && encounter.changeHp(party.chosen.key, text)) text = ""; }
                Keys.onEscapePressed: { text = ""; list.forceActiveFocus() }
            }
            Label {
                Layout.fillWidth: true
                // Wraps into what the field leaves, rather than taking its room.
                Layout.preferredWidth: 200
                text: (win.mouseMode ? qsTr("7 is damage, +5 heals, t5 gives temporary hit points. A row's ⋯ button has the rest.") : qsTr("7 is damage, +5 heals, t5 gives temporary hit points. %1 conditions, Enter types the initiative, Delete takes them out of the fight.").arg(win.k("conditions")))
                color: win.subtle
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
        }
    }

    // A save or a check for the party, the monsters or everyone, against a
    // DC if there is one: each one's roll, and who passed.
    Dialog {
        id: groupDialog
        objectName: "groupRollDialog"
        anchors.centerIn: Overlay.overlay
        width: Math.min(560, win.width - 40)
        height: Math.min(640, win.height - 40)
        modal: true
        focus: true
        title: qsTr("Group roll")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        property string who: "party"
        property string mode: "normal"
        // Saves first, then the skills, then plain ability checks.
        readonly property var choices: {
            const out = []
            for (const a of ["str", "dex", "con", "int", "wis", "cha"])
                out.push({ what: "save:" + a, text: qsTr("%1 save").arg(win.abilityName(a)) })
            for (const s of Object.keys(backend.catalog.skills || {}).sort(function (a, b) { return win.skillName(a).localeCompare(win.skillName(b)) }))
                out.push({ what: "check:" + s, text: qsTr("%1 check").arg(win.skillName(s)) })
            for (const a of ["str", "dex", "con", "int", "wis", "cha"])
                out.push({ what: "check:" + a, text: qsTr("%1 check").arg(win.abilityName(a)) })
            return out
        }
        readonly property var outcome: encounter.group
        readonly property var results: outcome.results || []
        function roll() {
            encounter.groupRoll(choices[whatBox.currentIndex].what, who, parseInt(dcField.text) || 0, mode)
        }
        onAboutToShow: whatBox.forceActiveFocus()
        onClosed: party.refocus()

        contentItem: ColumnLayout {
            spacing: 10
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Keys.onReturnPressed: groupDialog.roll()
            Keys.onEnterPressed: groupDialog.roll()

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                ComboBox {
                    id: whatBox
                    objectName: "groupWhat"
                    Layout.fillWidth: true
                    model: groupDialog.choices
                    textRole: "text"
                    Material.roundedScale: theme.radius
                    Keys.onReturnPressed: function (event) { if (!popup.visible) { groupDialog.roll(); event.accepted = true } else event.accepted = false }
                }
                TextField {
                    id: dcField
                    objectName: "groupDc"
                    Layout.preferredWidth: 90
                    placeholderText: qsTr("DC")
                    validator: IntValidator { bottom: 1; top: 40 }
                    Material.roundedScale: theme.radius
                    onAccepted: groupDialog.roll()
                }
            }
            Flow {
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                    model: [["party", qsTr("The party")], ["monsters", qsTr("The monsters")], ["everyone", qsTr("Everyone")]]
                    Pill {
                        required property var modelData
                        text: modelData[1]
                        on: groupDialog.who === modelData[0]
                        onClicked: groupDialog.who = modelData[0]
                    }
                }
                Item { width: 12; height: 1 }
                Repeater {
                    model: [["normal", qsTr("Normal")], ["adv", qsTr("Advantage")], ["dis", qsTr("Disadvantage")]]
                    Pill {
                        required property var modelData
                        text: modelData[1]
                        on: groupDialog.mode === modelData[0]
                        onClicked: groupDialog.mode = modelData[0]
                    }
                }
            }
            Button {
                objectName: "groupRollGo"
                text: qsTr("Roll") + win.fixedHint("Enter")
                highlighted: true
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                onClicked: groupDialog.roll()
            }
            Label {
                visible: groupDialog.results.length > 0
                Layout.fillWidth: true
                font.bold: true
                text: {
                    const r = groupDialog.outcome
                    const choice = groupDialog.choices.find(function (c) { return c.what === r.what })
                    const passed = groupDialog.results.filter(function (x) { return x.pass === true }).length
                    return (choice ? choice.text : "") + (r.dc > 0 ? " · " + qsTr("DC %1").arg(r.dc) + " · "
                            + qsTr("%1 of %2 pass").arg(passed).arg(groupDialog.results.length) : "")
                }
            }
            ListView {
                objectName: "groupResults"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: groupDialog.results
                spacing: 2
                delegate: RowLayout {
                    required property var modelData
                    width: ListView.view.width
                    spacing: 10
                    Label {
                        Layout.fillWidth: true
                        text: modelData.name
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: modelData.kind === "monster" ? (theme.colors.red || theme.foreground) : theme.foreground
                    }
                    Label {
                        text: (modelData.rolls.length > 1 ? modelData.rolls.join(" / ") + " → " : "") + modelData.natural
                              + " " + win.signed(modelData.bonus) + (modelData.known ? "" : "?")
                        color: win.subtle
                    }
                    Label {
                        Layout.preferredWidth: 36
                        horizontalAlignment: Text.AlignRight
                        text: modelData.total
                        font.bold: true
                        font.pixelSize: 16
                    }
                    Label {
                        Layout.preferredWidth: 18
                        text: modelData.pass === undefined ? "" : modelData.pass ? "✓" : "✗"
                        color: modelData.pass ? theme.accent : (theme.colors.red || theme.foreground)
                        font.bold: true
                    }
                }
            }
            Label {
                visible: groupDialog.results.some(function (x) { return !x.known })
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: win.subtle
                text: qsTr("? A monster without a stat block rolls at +0.")
            }
        }
        footer: DialogButtonBox {
            standardButtons: Dialog.Close
        }
    }

    MonsterPicker {
        id: monsterPicker
        encounter: party.encounter
        onClosed: party.refocus()
    }

    // Conditions for whoever is highlighted: a character's are their own.
    Dialog {
        id: conditionDialog
        objectName: "partyConditions"
        property string key: ""
        property int choice: 0
        readonly property var names: (backend.catalog.conditions || []).map(function (c) { return c.name })
        readonly property var on: {
            for (const r of party.rows) if (r.key === key) return r.conditions || []
            return []
        }
        anchors.centerIn: Overlay.overlay
        width: Math.min(420, win.width - 40)
        modal: true
        focus: true
        title: party.chosen ? qsTr("Conditions: %1").arg(party.chosen.name) : qsTr("Conditions")
        standardButtons: Dialog.Close
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onClosed: party.refocus()

        contentItem: ColumnLayout {
            spacing: 0
            focus: true
            Keys.onUpPressed: conditionDialog.choice = Math.max(0, conditionDialog.choice - 1)
            Keys.onDownPressed: conditionDialog.choice = Math.min(conditionDialog.names.length - 1, conditionDialog.choice + 1)
            Keys.onReturnPressed: encounter.toggleCondition(conditionDialog.key, conditionDialog.names[conditionDialog.choice])
            Keys.onEnterPressed: encounter.toggleCondition(conditionDialog.key, conditionDialog.names[conditionDialog.choice])
            Keys.onSpacePressed: encounter.toggleCondition(conditionDialog.key, conditionDialog.names[conditionDialog.choice])
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: conditionDialog.names
                Rectangle {
                    id: conditionRow
                    required property var modelData
                    required property int index
                    readonly property bool on: conditionDialog.on.indexOf(modelData) >= 0
                    Layout.fillWidth: true
                    implicitHeight: 30
                    radius: Math.min(4, theme.radius)
                    color: index === conditionDialog.choice ? theme.colors.selection : "transparent"
                    TapHandler { onTapped: { conditionDialog.choice = index; encounter.toggleCondition(conditionDialog.key, modelData) } }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        Rectangle {
                            implicitWidth: 12
                            implicitHeight: 12
                            radius: Math.min(3, theme.radius)
                            color: conditionRow.on ? theme.accent : "transparent"
                            border.color: conditionRow.on ? theme.accent : win.subtle
                            border.width: 1.5
                        }
                        Label {
                            Layout.fillWidth: true
                            text: modelData
                            font.bold: conditionRow.on
                        }
                    }
                }
            }
        }
    }

    // Ending a fight sends the monsters away: asked first.
    Dialog {
        id: endDialog
        objectName: "endFightDialog"
        anchors.centerIn: Overlay.overlay
        width: Math.min(420, win.width - 40)
        modal: true
        focus: true
        title: qsTr("End the fight?")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onClosed: party.refocus()
        contentItem: Label {
            text: qsTr("The monsters leave and initiative is cleared. The party's hit points and conditions stay as they are.")
            wrapMode: Text.Wrap
            color: win.subtle
        }
        footer: DialogButtonBox {
            Button {
                text: qsTr("Keep fighting")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                Material.roundedScale: theme.radius
            }
            Button {
                text: qsTr("End the fight")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                Material.roundedScale: theme.radius
            }
        }
        onAccepted: { encounter.end(); party.selected = 0 }
    }
}
