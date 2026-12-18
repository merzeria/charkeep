import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The rules a table looks up mid-game: conditions, exhaustion, cover, DCs,
// concentration, travel and the rest, in the 2014 or the 2024 wording.
// Typing filters it.
Popup {
    id: reference
    objectName: "rulesReference"
    anchors.centerIn: Overlay.overlay
    width: Math.min(760, Overlay.overlay ? Overlay.overlay.width - 40 : 760)
    height: Math.min(720, Overlay.overlay ? Overlay.overlay.height - 40 : 720)
    modal: true
    focus: true
    padding: 20
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        radius: theme.radius
    }

    property string rules: "2014"
    onAboutToShow: {
        rules = backend.character.rules === "2024" ? "2024" : "2014"
        search.text = ""
        search.forceActiveFocus()
        view.contentY = 0
    }

    // Each section with its rows, in the rules chosen, and only what the
    // search matches.
    readonly property var sections: {
        const catalog = backend.catalog
        const pick = function (row) {
            return { name: row.name, text: reference.rules === "2024" && row.text2024 ? row.text2024 : row.text }
        }
        const out = []
        out.push({ title: qsTr("Conditions"), rows: (catalog.conditions || []).map(pick) })
        const ex = (catalog.exhaustion || {})[reference.rules]
        out.push({ title: qsTr("Exhaustion"),
                   rows: Array.isArray(ex) ? ex.map(function (t, i) { return { name: qsTr("Level %1").arg(i + 1), text: t } })
                                           : [{ name: qsTr("Exhaustion"), text: ex || "" }] })
        for (const s of catalog.reference || [])
            out.push({ title: s.title, rows: s.rows.map(pick) })
        if (reference.rules === "2024") {
            const m = catalog.masteries || {}
            out.push({ title: qsTr("Weapon mastery"), rows: Object.keys(m).sort().map(function (k) { return { name: k, text: m[k] } }) })
        }
        const q = search.text.trim().toLowerCase()
        if (q === "")
            return out
        return out.map(function (s) {
            const all = s.title.toLowerCase().indexOf(q) >= 0
            return { title: s.title, rows: s.rows.filter(function (r) {
                return all || r.name.toLowerCase().indexOf(q) >= 0 || String(r.text).toLowerCase().indexOf(q) >= 0 }) }
        }).filter(function (s) { return s.rows.length > 0 })
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Label {
                text: qsTr("Rules")
                font.pixelSize: 22
                font.bold: true
            }
            TextField {
                id: search
                objectName: "referenceSearch"
                Layout.fillWidth: true
                placeholderText: qsTr("Search, such as cover or grappled")
                Material.roundedScale: theme.radius
                Keys.onEscapePressed: reference.close()
                Keys.onDownPressed: view.flick(0, -800)
                Keys.onUpPressed: view.flick(0, 800)
                Keys.onPressed: function (event) {
                    if (event.key === Qt.Key_PageDown) { view.contentY = Math.min(view.contentHeight - view.height, view.contentY + view.height * 0.8); event.accepted = true }
                    else if (event.key === Qt.Key_PageUp) { view.contentY = Math.max(0, view.contentY - view.height * 0.8); event.accepted = true }
                }
            }
            Pill {
                text: "2014"
                on: reference.rules === "2014"
                onClicked: reference.rules = "2014"
            }
            Pill {
                text: "2024"
                on: reference.rules === "2024"
                onClicked: reference.rules = "2024"
            }
        }

        Flickable {
            id: view
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentHeight: body.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { }

            ColumnLayout {
                id: body
                width: view.width - 14
                spacing: 4

                Repeater {
                    model: reference.sections
                    ColumnLayout {
                        id: section
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 7
                        Label {
                            Layout.topMargin: 10
                            text: section.modelData.title
                            textFormat: Text.PlainText
                            font.bold: true
                            font.pixelSize: 16
                            color: theme.accent
                        }
                        Repeater {
                            model: section.modelData.rows
                            RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 14
                                Label {
                                    Layout.preferredWidth: 170
                                    Layout.alignment: Qt.AlignTop
                                    text: modelData.name
                                    textFormat: Text.PlainText
                                    font.bold: true
                                    wrapMode: Text.Wrap
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.text
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    color: win.subtle
                                }
                            }
                        }
                    }
                }
                Label {
                    visible: reference.sections.length === 0
                    text: qsTr("Nothing matches.")
                    color: win.subtle
                }
            }
        }
    }
}
