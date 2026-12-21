import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The first thing a new player sees, with no characters yet: the three ways
// to start. The sample party lives in a folder of its own, so trying the app
// never mixes made-up characters in with real ones.
Item {
    id: welcome
    objectName: "welcomeView"

    component Choice: Rectangle {
        id: choice
        property string title
        property string detail
        property string key
        signal picked()
        // An equal share of the row.
        Layout.preferredWidth: page.cardWidth
        Layout.fillHeight: true
        implicitHeight: choiceColumn.implicitHeight + 40
        radius: theme.radius
        color: hover.hovered ? Qt.alpha(theme.accent, 0.10) : win.surface
        border.width: 1
        border.color: hover.hovered ? theme.accent : theme.colors.selection || win.subtle
        HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: choice.picked() }
        ColumnLayout {
            id: choiceColumn
            anchors.fill: parent
            anchors.margins: 20
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: choice.title
                font.pixelSize: 18
                font.bold: true
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                Layout.fillHeight: true
                verticalAlignment: Text.AlignTop
                text: choice.detail
                color: win.subtle
                wrapMode: Text.Wrap
            }
            Label {
                visible: !win.mouseMode && choice.key !== ""
                text: choice.key
                font.bold: true
                color: theme.accent
            }
        }
    }

    ColumnLayout {
        id: page
        anchors.centerIn: parent
        width: Math.min(parent.width - 56, 820)
        spacing: 18
        // Three cards side by side when there's room, else one under another;
        // sized from the page, not the grid, which sizes itself from them.
        readonly property int columns: width >= 700 ? 3 : 1
        readonly property real cardWidth: (width - 14 * (columns - 1)) / columns

        Label {
            Layout.fillWidth: true
            text: qsTr("Welcome to Character Keeper")
            font.pixelSize: 30
            font.bold: true
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Your D&D characters at the table: hit points and conditions, spells and rests, the party's fights and levelling up, kept together with their PDF sheets.")
            color: win.subtle
            wrapMode: Text.Wrap
        }
        GridLayout {
            id: choices
            Layout.fillWidth: true
            Layout.topMargin: 6
            columns: page.columns
            columnSpacing: 14
            rowSpacing: 14
            Choice {
                objectName: "welcomeAddPdf"
                title: qsTr("Add from a PDF sheet")
                detail: qsTr("A character you already have, from D&D Beyond or the official fillable sheet, or one someone shared with you. Your file is copied, and stays as it was.")
                key: win.k("addFromPdf")
                onPicked: backend.addFromPdf()
            }
            Choice {
                objectName: "welcomeBuild"
                title: qsTr("Build a new character")
                detail: qsTr("Step by step: rules, class, species, background, ability scores and equipment, with a sheet made at the end.")
                key: win.k("newCharacter")
                onPicked: win.newCharacter()
            }
            Choice {
                objectName: "welcomeSample"
                title: qsTr("Try it with a sample party")
                detail: qsTr("Three made-up adventurers to click around with, in a folder of their own. Leave them from the top of the window whenever you like.")
                visible: !backend.dataFolderFixed
                onPicked: backend.startSample()
            }
        }
        Label {
            Layout.fillWidth: true
            Layout.topMargin: 6
            visible: !backend.dataFolderFixed
            text: "<a href=\"settings\">" + qsTr("Characters on another computer, or in OneDrive? Choose their folder in Settings.") + "</a>"
            textFormat: Text.StyledText
            linkColor: theme.accent
            wrapMode: Text.Wrap
            onLinkActivated: win.go("settings")
            HoverHandler { cursorShape: Qt.PointingHandCursor }
        }
        Label {
            Layout.fillWidth: true
            visible: backend.dataNote.kind === "failed"
            text: qsTr("The sample party couldn't be made. Is there room on the disk?")
            color: theme.colors.red || theme.accent
            wrapMode: Text.Wrap
        }
    }
}
