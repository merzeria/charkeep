import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// What the character's features say, as their sheet has them: the class's,
// the subclass's, the species', the feats'. The things read out most at the
// table, so each shows in full, with a search over names and descriptions.
Item {
    id: page

    readonly property string pdf: backend.character.pdf || ""
    readonly property bool current: pdf !== "" && backend.traitsPdf === pdf
    readonly property bool reading: backend.loading.indexOf("traits") >= 0
    property string query: ""
    property int selected: 0

    // A row for each section title and each feature, with the search applied.
    readonly property var rows: {
        const out = []
        if (!current)
            return out
        const q = query.trim().toLowerCase()
        const has = function (text) { return String(text || "").toLowerCase().indexOf(q) >= 0 }
        for (const section of backend.traits) {
            const features = (section.features || []).filter(function (f) {
                if (q === "" || has(section.title) || has(f.name) || has(f.text)) return true
                return (f.options || []).some(function (o) { return has(o.name) || has(o.text) })
            })
            if (features.length === 0)
                continue
            if (section.title)
                out.push({ kind: "section", title: section.title })
            for (const f of features)
                out.push({ kind: "feature", feature: f })
        }
        return out
    }
    // On a feature, never on a section's title.
    onRowsChanged: {
        selected = Math.max(0, Math.min(selected, rows.length - 1))
        if (rows.length > 0 && rows[selected].kind !== "feature") move(1)
    }

    // Once the window has finished switching to the page: starting a read
    // changes what the window's view is worked out from.
    function load() { Qt.callLater(backend.loadTraits) }
    onPdfChanged: if (visible) load()
    onVisibleChanged: if (visible) load()

    function move(delta) {
        // Steps over the section titles to the next feature.
        let i = selected
        do { i += delta } while (i >= 0 && i < rows.length && rows[i].kind !== "feature")
        if (i < 0 || i >= rows.length)
            return
        selected = i
        list.positionViewAtIndex(i, ListView.Contain)
    }
    function focusSearch() { search.forceActiveFocus() }
    // Escape in the search: the window's Escape takes the key, and asks this.
    function leaveSearch() {
        if (!search.activeFocus)
            return
        search.text = ""
        query = ""
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            Label {
                Layout.fillWidth: true
                text: qsTr("Features")
                font.pixelSize: 20
                font.bold: true
                elide: Text.ElideRight
            }
            TextField {
                id: search
                objectName: "featureSearch"
                Layout.preferredWidth: Math.min(260, page.width / 2)
                visible: page.current
                placeholderText: qsTr("Search  (/)")
                Material.roundedScale: theme.radius
                onTextEdited: { page.query = text; page.selected = 0; list.positionViewAtBeginning() }
                onAccepted: listPane.forceActiveFocus()
            }
        }

        ListView {
            id: list
            objectName: "featureList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 4
            model: page.rows
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { }

            delegate: Loader {
                id: row
                required property var modelData
                required property int index
                width: ListView.view.width - 12
                sourceComponent: modelData.kind === "section" ? sectionTitle : featureCard

                Component {
                    id: sectionTitle
                    Label {
                        topPadding: row.index === 0 ? 0 : 14
                        bottomPadding: 2
                        leftPadding: 12
                        text: row.modelData.title
                        textFormat: Text.PlainText
                        font.pixelSize: 12
                        font.bold: true
                        color: win.subtle
                    }
                }

                Component {
                    id: featureCard
                    Rectangle {
                        id: card
                        readonly property var f: row.modelData.feature
                        implicitHeight: body.implicitHeight + 20
                        radius: Math.min(4, theme.radius)
                        color: row.index === page.selected ? theme.colors.selection : "transparent"
                        TapHandler { onTapped: page.selected = row.index }

                        ColumnLayout {
                            id: body
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 10
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 4

                            RowLayout {
                                Layout.fillWidth: true
                                visible: card.f.name !== ""
                                spacing: 10
                                Label {
                                    Layout.fillWidth: true
                                    text: card.f.name
                                    textFormat: Text.PlainText
                                    font.bold: true
                                    wrapMode: Text.Wrap
                                }
                                Label {
                                    text: card.f.source || ""
                                    textFormat: Text.PlainText
                                    color: win.subtle
                                    font.pixelSize: 12
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: text !== ""
                                text: (card.f.uses || []).join("   ·   ")
                                textFormat: Text.PlainText
                                color: theme.accent
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: text !== ""
                                text: card.f.text || ""
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                lineHeight: 1.15
                            }
                            // Choices made within it: trick shots, masteries.
                            Repeater {
                                model: card.f.options || []
                                ColumnLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    Layout.leftMargin: 16
                                    Layout.topMargin: 4
                                    spacing: 2
                                    Label {
                                        Layout.fillWidth: true
                                        text: modelData.name
                                        textFormat: Text.PlainText
                                        font.bold: true
                                        wrapMode: Text.Wrap
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        visible: text !== ""
                                        text: (modelData.uses || []).join("   ·   ")
                                        textFormat: Text.PlainText
                                        color: theme.accent
                                        font.pixelSize: 12
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        visible: text !== ""
                                        text: modelData.text || ""
                                        textFormat: Text.PlainText
                                        wrapMode: Text.Wrap
                                        lineHeight: 1.15
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        Label {
            objectName: "featuresEmpty"
            Layout.fillWidth: true
            Layout.fillHeight: page.rows.length === 0
            visible: page.rows.length === 0
            verticalAlignment: Text.AlignTop
            wrapMode: Text.Wrap
            color: win.subtle
            text: page.pdf === "" ? qsTr("Features and what they do are read from the character's PDF sheet, such as a D&D Beyond export. Add one with I.")
                : page.reading || !page.current ? qsTr("Reading the features from the sheet…")
                : page.query !== "" ? qsTr("No feature mentions “%1”.").arg(page.query)
                : qsTr("The sheet's Features & Traits are empty.")
        }
    }
}
