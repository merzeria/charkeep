import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// What the character's features say, as their sheet has them: the class's,
// the subclass's, the species', the feats'. The things read out most at the
// table, so each shows in full, with a search over names and descriptions.
// The player's own features come after, with what they do; a sheet's can be
// hidden (the sheet itself isn't changed) and shown again.
Item {
    id: page

    readonly property string pdf: backend.character.pdf || ""
    readonly property bool current: pdf !== "" && backend.traitsPdf === pdf
    readonly property bool reading: backend.loading.indexOf("traits") >= 0
    property string query: ""
    property int selected: 0
    property bool showHidden: false
    readonly property bool asking: featureDialog.opened

    readonly property var extras: backend.character.extras || ({})
    readonly property var hiddenNames: extras.hiddenFeatures || []
    readonly property int hiddenCount: {
        if (!current)
            return 0
        let n = 0
        for (const section of backend.traits)
            for (const f of section.features || [])
                if (f.name !== "" && hiddenNames.indexOf(f.name) >= 0) n++
        return n
    }
    readonly property var row: rows[selected] || ({})

    // A row for each section title and each feature, with the search applied.
    readonly property var rows: {
        const out = []
        const q = query.trim().toLowerCase()
        const has = function (text) { return String(text || "").toLowerCase().indexOf(q) >= 0 }
        const matches = function (f, title) {
            if (q === "" || has(title) || has(f.name) || has(f.text)) return true
            return (f.options || []).some(function (o) { return has(o.name) || has(o.text) })
        }
        const add = function (title, features) {
            const shown = features.filter(function (e) { return matches(e.feature, title) })
            if (shown.length === 0)
                return
            if (title)
                out.push({ kind: "section", title: title })
            for (const e of shown)
                out.push(Object.assign({ kind: "feature" }, e))
        }
        if (current) {
            for (const section of backend.traits) {
                const list = []
                for (const f of section.features || []) {
                    const hidden = f.name !== "" && hiddenNames.indexOf(f.name) >= 0
                    if (!hidden || showHidden)
                        list.push({ feature: f, sheet: true, hidden: hidden })
                }
                add(section.title, list)
            }
        } else if (pdf === "") {
            // Built in Character Keeper: what the builder chose, by name.
            const built = ((backend.character.build || {}).features || []).map(function (name) {
                return { feature: { name: String(name), source: "", uses: [], text: "", options: [] } }
            })
            add(qsTr("From the character builder"), built)
        }
        const own = (extras.traits || []).map(function (t, i) {
            const o = typeof t === "object" && t !== null ? t : { name: String(t) }
            return { own: true, index: i,
                     feature: { name: o.name || "", source: "", uses: o.uses ? [o.uses] : [], text: o.text || "", options: [] } }
        })
        add(qsTr("The character's own"), own)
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

    function add() { featureDialog.edit(-1) }
    // Enter: one of the player's own opens to be changed.
    function choose() { if (row.own) featureDialog.edit(row.index) }
    // Delete: the player's own goes; a sheet's is hidden, or shown again.
    function remove() {
        if (row.own) backend.removeExtra("trait", row.index)
        else if (row.sheet) backend.hideFeature(row.feature.name, !row.hidden)
    }
    function toggleHidden() { showHidden = !showHidden }
    // The highlighted feature's menu: the ⋯ button or a right-click.
    function rowActions() {
        if (row.own) return [{ text: qsTr("Change it") + win.fixedHint("Enter"), run: choose },
                             { text: qsTr("Remove it") + win.fixedHint("Del"), run: remove }]
        if (row.sheet) return [{ text: (row.hidden ? qsTr("Show it again") : qsTr("Hide it")) + win.fixedHint("Del"), run: remove }]
        return []
    }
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
            Button {
                objectName: "showHiddenButton"
                visible: page.hiddenCount > 0
                text: page.showHidden ? (qsTr("Leave out the hidden") + win.hint("filter")) : qsTr("%Ln hidden  (V)", "", page.hiddenCount)
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: page.toggleHidden()
            }
            Button {
                objectName: "addFeatureButton"
                text: qsTr("Add…")
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: page.add()
            }
            TextField {
                id: search
                objectName: "featureSearch"
                Layout.preferredWidth: Math.min(220, page.width / 3)
                visible: page.rows.length > 0 || page.query !== ""
                placeholderText: (qsTr("Search") + win.hint("search"))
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
                        opacity: row.modelData.hidden ? 0.5 : 1
                        color: row.index === page.selected ? theme.colors.selection : "transparent"
                        TapHandler { onTapped: page.selected = row.index }
                        TapHandler { acceptedButtons: Qt.RightButton; onTapped: featureMenu.open(true) }
                        RowMenu {
                            id: featureMenu
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 4
                            onOpening: page.selected = row.index
                            actions: page.rowActions
                        }

                        ColumnLayout {
                            id: body
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 10
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12 + featureMenu.width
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
                                    text: row.modelData.hidden ? qsTr("Hidden") : card.f.source || ""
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
            text: page.pdf === "" ? (win.mouseMode ? qsTr("Features and what they do are read from the character's PDF sheet, such as a D&D Beyond export. Add one with Add from PDF in the menu, or add the character's own features with Add.") : qsTr("Features and what they do are read from the character's PDF sheet, such as a D&D Beyond export. Add one with %1, or add the character's own features with %2.").arg(win.k("addFromPdf")).arg(win.k("add")))
                : page.reading || !page.current ? qsTr("Reading the features from the sheet…")
                : page.query !== "" ? qsTr("No feature mentions “%1”.").arg(page.query)
                : qsTr("The sheet's Features & Traits are empty.")
        }
        Label {
            objectName: "featureHint"
            Layout.fillWidth: true
            visible: page.row.own === true || page.row.sheet === true
            horizontalAlignment: Text.AlignRight
            elide: Text.ElideRight
            text: page.row.own ? (win.mouseMode ? "" : qsTr("Enter changes it · Delete removes it"))
                               : page.row.hidden ? (win.mouseMode ? "" : qsTr("Delete shows it again")) : (win.mouseMode ? "" : qsTr("Delete hides it; the sheet stays as it is"))
            color: win.subtle
            font.pixelSize: 12
        }
    }

    // A feature of the character's own, added or changed.
    Dialog {
        id: featureDialog
        objectName: "featureDialog"
        // Wide enough to write a paragraph in.
        width: Math.min(520, win.width - 40)
        property int index: -1
        property string problem: ""
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: index < 0 ? qsTr("Add a feature") : qsTr("Change a feature")
        standardButtons: Dialog.Ok | Dialog.Cancel
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        function edit(i) {
            const traits = page.extras.traits || []
            const t = i >= 0 && i < traits.length ? traits[i] : null
            const o = t === null ? {} : typeof t === "object" ? t : { name: String(t) }
            index = t === null ? -1 : i
            featureName.text = o.name || ""
            featureUses.text = o.uses || ""
            featureText.text = o.text || ""
            problem = ""
            open()
        }

        onOpened: featureName.forceActiveFocus()
        // The letter keys are the window's again.
        onClosed: listPane.forceActiveFocus()
        // Stays open, saying why, until it can be saved.
        onAccepted: {
            problem = backend.saveFeature(index, { name: featureName.text, uses: featureUses.text, text: featureText.text })
            if (problem !== "") open()
        }
        Component.onCompleted: standardButton(Dialog.Ok).text = qsTr("Save")

        ColumnLayout {
            width: parent.width
            spacing: 10
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            TextField {
                id: featureName
                objectName: "featureName"
                Layout.fillWidth: true
                placeholderText: qsTr("Name, such as Lucky Coin")
                maximumLength: 80
                Material.roundedScale: theme.radius
                onTextEdited: featureDialog.problem = ""
                onAccepted: featureUses.forceActiveFocus()
            }
            TextField {
                id: featureUses
                objectName: "featureUses"
                Layout.fillWidth: true
                placeholderText: qsTr("How often, if it matters: 1 / Long Rest")
                maximumLength: 80
                Material.roundedScale: theme.radius
                onAccepted: featureText.forceActiveFocus()
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 160
                TextArea {
                    id: featureText
                    objectName: "featureText"
                    placeholderText: qsTr("What it does")
                    wrapMode: TextArea.Wrap
                    textFormat: TextEdit.PlainText
                    Material.roundedScale: theme.radius
                    // Enter starts a new paragraph; Ctrl+Enter saves.
                    Keys.onPressed: function (event) {
                        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && (event.modifiers & Qt.ControlModifier)) {
                            featureDialog.accept()
                            event.accepted = true
                        }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                visible: featureDialog.problem !== ""
                wrapMode: Text.Wrap
                color: theme.colors.red
                text: featureDialog.problem === "exists" ? qsTr("The character already has a feature by that name.")
                    : featureDialog.problem === "name" ? qsTr("Give it a name.")
                    : featureDialog.problem === "full" ? qsTr("That's as many as a character can have.")
                    : qsTr("It couldn't be saved.")
            }
        }
    }
}
