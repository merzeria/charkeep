import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Monsters for the fight: Open5e's, searched by name, with their armour
// class, hit points and initiative filled in, or anything typed by hand.
Popup {
    id: picker
    objectName: "monsterPicker"

    property var encounter
    property string rules: "2014"
    property bool rollHp: false
    property string problem: ""
    readonly property string query: search.text.trim()
    readonly property var chosen: list.currentIndex >= 0 && list.currentIndex < entries.length ? entries[list.currentIndex] : null
    readonly property var entries: {
        const q = query.toLowerCase()
        const out = []
        if (q !== "") {
            for (const m of encounter.monsters) {
                if (m.name.toLowerCase().indexOf(q) >= 0) out.push(m)
                if (out.length >= 80) break
            }
            // The closest names first: those that start with what's typed.
            out.sort(function (a, b) {
                const sa = a.name.toLowerCase().indexOf(q) === 0 ? 0 : 1
                const sb = b.name.toLowerCase().indexOf(q) === 0 ? 0 : 1
                return sa - sb || a.name.length - b.name.length
            })
            out.push({ name: query, typed: true })
        }
        return out
    }

    // What's highlighted fills in the numbers, which can still be changed.
    onChosenChanged: {
        problem = ""
        if (!chosen || chosen.typed) return
        hpField.text = rollHp && chosen.dice ? chosen.dice : String(chosen.hp)
        acField.text = String(chosen.ac)
        initField.text = (chosen.init >= 0 ? "+" : "") + chosen.init
    }
    onRollHpChanged: if (chosen && !chosen.typed) hpField.text = rollHp && chosen.dice ? chosen.dice : String(chosen.hp)

    function add() {
        const name = chosen ? chosen.name : query
        const result = encounter.addMonster({
            name: name, count: parseInt(countField.text) || 1, hp: hpField.text.trim(),
            ac: acField.text.trim(), init: parseInt(initField.text) || 0,
            type: chosen && !chosen.typed ? chosen.type : "",
            ref: chosen && !chosen.typed ? chosen.ref || "" : "" })
        if (result === "") {
            close()
            return
        }
        problem = result === "name" ? qsTr("Type a name, or search for a monster.")
                : result === "hp" ? qsTr("Hit points are a number, or dice such as 2d6+2.")
                : qsTr("That's more than the fight can hold.")
        if (result === "hp") hpField.forceActiveFocus()
    }

    anchors.centerIn: Overlay.overlay
    width: Math.min(620, Overlay.overlay ? Overlay.overlay.width - 80 : 620)
    height: Math.min(600, Overlay.overlay ? Overlay.overlay.height - 80 : 600)
    modal: true
    focus: true
    padding: 20
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        radius: theme.radius
    }
    onOpened: {
        encounter.loadMonsters(rules)
        search.text = ""
        countField.text = "1"
        hpField.text = ""
        acField.text = ""
        initField.text = "+0"
        problem = ""
        list.currentIndex = 0
        search.forceActiveFocus()
    }
    onRulesChanged: if (opened) encounter.loadMonsters(rules)

    ColumnLayout {
        anchors.fill: parent
        spacing: 10
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: qsTr("Add monsters")
                font.pixelSize: 18
                font.bold: true
            }
            Pill { text: qsTr("2014 rules"); on: picker.rules === "2014"; onClicked: picker.rules = "2014" }
            Pill { text: qsTr("2024 rules"); on: picker.rules === "2024"; onClicked: picker.rules = "2024" }
        }
        TextField {
            id: search
            objectName: "monsterSearch"
            Layout.fillWidth: true
            placeholderText: qsTr("Search the monsters, or type any name")
            Material.roundedScale: theme.radius
            onTextChanged: list.currentIndex = 0
            Keys.onUpPressed: list.currentIndex = Math.max(0, list.currentIndex - 1)
            Keys.onDownPressed: list.currentIndex = Math.min(list.count - 1, list.currentIndex + 1)
            Keys.onReturnPressed: picker.add()
            Keys.onEnterPressed: picker.add()
        }
        ListView {
            id: list
            objectName: "monsterList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: picker.entries
            highlightMoveDuration: 0
            ScrollBar.vertical: ScrollBar { }
            delegate: Rectangle {
                id: option
                required property var modelData
                required property int index
                width: ListView.view.width
                height: optionRow.implicitHeight + 12
                radius: Math.min(4, theme.radius)
                color: index === list.currentIndex ? theme.colors.selection : "transparent"
                RowLayout {
                    id: optionRow
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Label {
                            Layout.fillWidth: true
                            text: option.modelData.typed ? qsTr("“%1”, by hand").arg(option.modelData.name) : option.modelData.name
                            textFormat: Text.PlainText
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: !option.modelData.typed
                            text: [option.modelData.type || "", option.modelData.group || ""].filter(function (s) { return s !== "" }).join(" · ")
                            textFormat: Text.PlainText
                            color: win.subtle
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                    }
                    Label {
                        visible: !option.modelData.typed
                        text: option.modelData.typed ? "" : qsTr("AC %1 · %2 HP").arg(option.modelData.ac).arg(option.modelData.hp)
                        color: win.subtle
                        font.pixelSize: 12
                    }
                }
                TapHandler {
                    onTapped: list.currentIndex = option.index
                    onDoubleTapped: { list.currentIndex = option.index; picker.add() }
                }
            }

            Label {
                anchors.centerIn: parent
                width: parent.width - 40
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                visible: list.count === 0
                text: backend.loading.indexOf("monsters") >= 0 ? qsTr("Getting the monsters from Open5e…")
                      : encounter.monsters.length === 0 ? qsTr("Open5e's monsters couldn't be reached. Type a name to add one by hand.")
                      : qsTr("Type a monster's name: %Ln to choose from.", "", encounter.monsters.length)
                color: win.subtle
            }
        }

        // The numbers, from the monster chosen or typed in.
        GridLayout {
            Layout.fillWidth: true
            columns: 4
            columnSpacing: 10
            rowSpacing: 6
            TextField {
                id: countField
                objectName: "monsterCount"
                Layout.preferredWidth: 90
                placeholderText: qsTr("How many")
                validator: IntValidator { bottom: 1; top: 20 }
                Material.roundedScale: theme.radius
                Keys.onReturnPressed: picker.add()
                Keys.onEnterPressed: picker.add()
            }
            TextField {
                id: hpField
                objectName: "monsterHp"
                Layout.fillWidth: true
                placeholderText: qsTr("Hit points, or dice")
                Material.roundedScale: theme.radius
                Keys.onReturnPressed: picker.add()
                Keys.onEnterPressed: picker.add()
            }
            TextField {
                id: acField
                objectName: "monsterAc"
                Layout.preferredWidth: 90
                placeholderText: qsTr("AC")
                validator: IntValidator { bottom: 0; top: 50 }
                Material.roundedScale: theme.radius
                Keys.onReturnPressed: picker.add()
                Keys.onEnterPressed: picker.add()
            }
            TextField {
                id: initField
                objectName: "monsterInit"
                Layout.preferredWidth: 110
                placeholderText: qsTr("Initiative")
                validator: RegularExpressionValidator { regularExpression: /^[+-]?\d{0,2}$/ }
                Material.roundedScale: theme.radius
                Keys.onReturnPressed: picker.add()
                Keys.onEnterPressed: picker.add()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Pill {
                visible: !!picker.chosen && !!picker.chosen.dice
                text: qsTr("Roll hit points")
                on: picker.rollHp
                onClicked: picker.rollHp = !picker.rollHp
            }
            Label {
                Layout.fillWidth: true
                text: picker.problem !== "" ? picker.problem : (win.mouseMode ? "" : qsTr("↑ ↓ to choose, Enter to add, Esc to close"))
                color: picker.problem !== "" ? theme.colors.red : win.subtle
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
            Button {
                objectName: "addMonsterButton"
                text: qsTr("Add")
                highlighted: true
                Material.roundedScale: theme.radius
                onClicked: picker.add()
            }
        }
    }
}
