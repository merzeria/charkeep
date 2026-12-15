import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// A character between level-ups: what the last one did, and the next.
Item {
    id: overview

    readonly property var character: backend.character
    readonly property var result: backend.result
    readonly property var hp: character.hp || ({})

    // The window's H and X.
    function focusHp() { hpField.forceActiveFocus() }
    function focusXp() { xpField.forceActiveFocus() }

    Flickable {
        anchors.fill: parent
        contentHeight: column.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        ColumnLayout {
            id: column
            width: parent.width
            spacing: 18

            // The level-up that just finished, and anything to check by hand.
            Rectangle {
                objectName: "resultCard"
                Layout.fillWidth: true
                visible: overview.result.ok === true
                implicitHeight: resultColumn.implicitHeight + 32
                radius: theme.radius
                color: Qt.alpha(theme.colors.green, 0.12)
                border.color: theme.colors.green

                ColumnLayout {
                    id: resultColumn
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 6
                    Label {
                        objectName: "resultTitle"
                        Layout.fillWidth: true
                        text: qsTr("%1 is now level %2").arg(overview.result.name || "").arg(overview.result.level || 0)
                        textFormat: Text.PlainText
                        font.pixelSize: 18
                        font.bold: true
                        wrapMode: Text.Wrap
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: (overview.result.pdf || "") !== ""
                        text: qsTr("Written to %1. The previous version is kept beside it as %2.")
                              .arg(win.fileName(overview.result.pdf)).arg(win.fileName(overview.result.pdf) + ".bak")
                        textFormat: Text.PlainText
                        color: win.subtle
                        wrapMode: Text.Wrap
                    }
                    Repeater {
                        model: overview.result.notes || []
                        delegate: Label {
                            required property var modelData
                            Layout.fillWidth: true
                            text: "• " + win.noteText(modelData)
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }

            // What a sheet write or a new character just did.
            Rectangle {
                objectName: "noticeCard"
                Layout.fillWidth: true
                visible: (backend.notice.kind || "") !== ""
                implicitHeight: noticeColumn.implicitHeight + 32
                radius: theme.radius
                color: Qt.alpha(theme.colors.green, 0.12)
                border.color: theme.colors.green

                ColumnLayout {
                    id: noticeColumn
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 6
                    Label {
                        objectName: "noticeTitle"
                        Layout.fillWidth: true
                        font.pixelSize: 18
                        font.bold: true
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: {
                            const n = backend.notice
                            if (n.kind === "created") return qsTr("%1 is ready").arg(n.name || "")
                            if (n.kind === "imported") return qsTr("%1 is added").arg(n.name || "")
                            if (n.kind === "applied") return qsTr("Equipment written to %1").arg(win.fileName(n.path))
                            if (n.kind === "sheet") return qsTr("A printable sheet is ready")
                            return ""
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: win.subtle
                        textFormat: Text.PlainText
                        text: {
                            const n = backend.notice
                            if (n.kind === "created") return qsTr("Press E for what they carry, or S to make a printable sheet, which becomes their sheet.")
                            if (n.kind === "imported") return n.copied ? qsTr("Their sheet is copied to %1, and the copy is the one Omasheet writes to. The original is left as it was.").arg(n.path)
                                                                       : qsTr("Their sheet is %1.").arg(n.path)
                            if (n.kind === "applied") return qsTr("Attacks, Armor Class, gear, coins and attunement. The previous version is kept beside it as %1.").arg(win.fileName(n.path) + ".bak")
                            if (n.kind === "sheet") return (n.linked ? qsTr("Saved as %1, and it's now this character's sheet: level-ups and equipment are written to it.")
                                                                  : qsTr("Saved as %1. The character's own sheet stays as it was.")).arg(n.path)
                            return ""
                        }
                    }
                    Repeater {
                        model: backend.notice.notes || []
                        delegate: Label {
                            required property var modelData
                            Layout.fillWidth: true
                            text: "• " + win.noteText(modelData)
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                        }
                    }
                    Button {
                        visible: backend.notice.kind === "sheet"
                        text: qsTr("Open it to print")
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.openNoticeFile()
                    }
                }
            }

            // The next level-up.
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: nextColumn.implicitHeight + 48
                radius: theme.radius
                color: win.surface

                ColumnLayout {
                    id: nextColumn
                    anchors.fill: parent
                    anchors.margins: 24
                    spacing: 10

                    Label {
                        objectName: "nextLevel"
                        text: backend.targetLevel > 0
                              ? qsTr("Level %1 → %2").arg(overview.character.sheetLevel || 1).arg(backend.targetLevel)
                              : qsTr("Level %1").arg(overview.character.sheetLevel || 1)
                        font.pixelSize: 32
                        font.bold: true
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: win.subtle
                        text: (overview.character.sheetLevel || 1) >= 20
                              ? qsTr("Level 20 is as far as the rules go.")
                              : overview.character.due
                                ? qsTr("Ready for level %1: hit points, any new choices, and every number that changes, step by step, written to the sheet at the end.").arg(backend.targetLevel)
                                : overview.character.milestone
                                  ? qsTr("Milestone levelling: level up when your table does.")
                                  : qsTr("%1 XP, %2 more to reach level %3.")
                                    .arg((overview.character.xp || 0).toLocaleString(Qt.locale(translator.language), "f", 0))
                                    .arg(backend.xpNeeded.toLocaleString(Qt.locale(translator.language), "f", 0))
                                    .arg((overview.character.sheetLevel || 1) + 1)
                    }
                    // XP, or for milestone levelling the level, as the table
                    // hands it out.
                    TextField {
                        id: xpField
                        objectName: "xpField"
                        Layout.fillWidth: true
                        Layout.maximumWidth: 420
                        property bool bad: false
                        placeholderText: overview.character.milestone ? qsTr("Set the level  (X)") : qsTr("Give XP  (X)")
                        Material.roundedScale: theme.radius
                        Material.accent: bad ? theme.colors.red : theme.accent
                        onTextEdited: bad = false
                        onAccepted: {
                            if (backend.giveXp(text)) {
                                text = ""
                                listPane.forceActiveFocus()
                            } else {
                                bad = true
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: xpField.bad ? theme.colors.red : win.subtle
                        font.pixelSize: 12
                        text: overview.character.milestone ? qsTr("4 sets the level, +1 raises it by one.")
                                                           : qsTr("300 adds XP, -50 takes it away, =6500 sets it.")
                    }
                    Button {
                        id: levelButton
                        objectName: "levelUpButton"
                        Layout.topMargin: 6
                        visible: backend.targetLevel > 0
                        text: qsTr("Level up to %1").arg(backend.targetLevel)
                        highlighted: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.startLevelUp()
                        contentItem: Label {
                            text: levelButton.text
                            font: levelButton.font
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }

            // Hit points, as they go at the table.
            Rectangle {
                objectName: "hpCard"
                Layout.fillWidth: true
                implicitHeight: hpColumn.implicitHeight + 48
                radius: theme.radius
                color: win.surface

                ColumnLayout {
                    id: hpColumn
                    anchors.fill: parent
                    anchors.margins: 24
                    spacing: 10

                    RowLayout {
                        spacing: 10
                        Label {
                            text: qsTr("Hit points")
                            font.bold: true
                            color: win.subtle
                            Layout.alignment: Qt.AlignBaseline
                        }
                        Label {
                            objectName: "hpNow"
                            visible: (overview.hp.max || 0) > 0
                            text: qsTr("%1 / %2").arg(overview.hp.current || 0).arg(overview.hp.max || 0)
                            font.pixelSize: 24
                            font.bold: true
                            Layout.alignment: Qt.AlignBaseline
                        }
                        Label {
                            visible: (overview.hp.temp || 0) > 0
                            text: qsTr("+%1 temporary").arg(overview.hp.temp || 0)
                            color: theme.accent
                            font.bold: true
                            Layout.alignment: Qt.AlignBaseline
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        visible: (overview.hp.max || 0) > 0
                        implicitHeight: 6
                        radius: Math.min(3, theme.radius)
                        color: Qt.alpha(theme.foreground, 0.12)
                        Rectangle {
                            width: parent.width * Math.min(1, (overview.hp.current || 0) / Math.max(1, overview.hp.max || 1))
                            height: parent.height
                            radius: parent.radius
                            color: (overview.hp.current || 0) * 4 <= (overview.hp.max || 0) ? theme.colors.red : theme.accent
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: (overview.hp.max || 0) <= 0
                        wrapMode: Text.Wrap
                        color: win.subtle
                        text: qsTr("No hit points yet. Type max and the maximum, such as max 12.")
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        TextField {
                            id: hpField
                            objectName: "hpField"
                            Layout.fillWidth: true
                            Layout.maximumWidth: 420
                            property bool bad: false
                            placeholderText: qsTr("Damage or healing  (H)")
                            Material.roundedScale: theme.radius
                            Material.accent: bad ? theme.colors.red : theme.accent
                            onTextEdited: bad = false
                            onAccepted: {
                                if (backend.changeHp(text)) {
                                    text = ""
                                    listPane.forceActiveFocus()
                                } else {
                                    bad = true
                                }
                            }
                        }
                        Button {
                            text: qsTr("Long rest  (L)")
                            flat: true
                            enabled: (overview.hp.max || 0) > 0
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.longRest()
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: hpField.bad ? theme.colors.red : win.subtle
                        font.pixelSize: 12
                        text: qsTr("7 is damage, which temporary hit points take first. +5 heals, t5 gives temporary hit points, =30 sets them, max 40 sets the maximum.")
                    }
                }
            }

            // The character's pages beyond the level-up.
            Flow {
                Layout.fillWidth: true
                spacing: 8
                Button {
                    text: qsTr("Equipment  (E)")
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: win.mode = "equipment"
                }
                Button {
                    text: qsTr("Bonuses and traits  (B)")
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: win.mode = "extras"
                }
                Button {
                    objectName: "sheetButton"
                    text: backend.loading.indexOf("fill") >= 0 ? qsTr("Making the sheet…") : qsTr("Printable sheet  (S)")
                    enabled: backend.loading.indexOf("fill") < 0
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: backend.makeSheet()
                }
                Button {
                    visible: backend.guideUrl !== ""
                    text: qsTr("Class guide on rpgbot.net  (G)")
                    flat: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: backend.openGuide()
                }
            }

            // What the app knows about the character beyond the sheet.
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 24
                rowSpacing: 10

                Label { text: qsTr("At a glance"); color: win.subtle }
                Label {
                    objectName: "glance"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: qsTr("AC %1 · Initiative %2 · Speed %3")
                          .arg(backend.derived.ac || 10).arg(win.signed(backend.derived.initiative || 0))
                          .arg(backend.derived.speed || "—")
                }
                Label { text: qsTr("Attacks"); color: win.subtle }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: (backend.derived.attacks || []).map(function (a) { return a.name + " " + a.bonus + " (" + a.damage + ")" }).join(", ")
                }

                Label { text: qsTr("Subclass"); color: win.subtle }
                Label {
                    Layout.fillWidth: true
                    text: overview.character.subclass && overview.character.subclass.name
                          ? overview.character.subclass.name
                          : qsTr("Not known yet. The next level-up asks once its level is reached.")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                Label { text: qsTr("Sheet"); color: win.subtle }
                Label {
                    Layout.fillWidth: true
                    text: overview.character.pdf || qsTr("None linked. Press S to make a printable one, or I to add the character again from their own PDF.")
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                }
                Label {
                    visible: (overview.character.feats || []).length > 0
                    text: qsTr("Feats")
                    color: win.subtle
                }
                Label {
                    Layout.fillWidth: true
                    visible: (overview.character.feats || []).length > 0
                    text: (overview.character.feats || []).join(", ")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                Label {
                    visible: (overview.character.spells || []).length > 0
                    text: qsTr("Spells")
                    color: win.subtle
                }
                Label {
                    Layout.fillWidth: true
                    visible: (overview.character.spells || []).length > 0
                    text: (overview.character.spells || []).join(", ")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
            }
        }
    }
}
