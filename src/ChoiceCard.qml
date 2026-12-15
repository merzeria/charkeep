import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A large option to pick, such as the average or a roll: a big value, what
// it is, and whether it's the one chosen.
Rectangle {
    id: card

    property string value
    property string caption
    property string detail
    property bool chosen: false
    property bool available: true
    signal picked()

    implicitWidth: 220
    implicitHeight: content.implicitHeight + 36
    radius: theme.radius
    color: chosen ? Qt.alpha(theme.accent, 0.16) : win.surface
    border.width: chosen ? 2 : 1
    border.color: chosen ? theme.accent : theme.colors.selection
    opacity: available ? 1 : 0.45

    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.margins: 18
        spacing: 4
        Label {
            Layout.fillWidth: true
            text: card.value
            textFormat: Text.PlainText
            font.pixelSize: 30
            font.bold: true
            color: card.chosen ? theme.accent : theme.foreground
        }
        Label {
            Layout.fillWidth: true
            text: card.caption
            font.bold: true
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            visible: card.detail !== ""
            text: card.detail
            textFormat: Text.PlainText
            color: win.subtle
            wrapMode: Text.Wrap
        }
    }
    TapHandler {
        enabled: card.available
        onTapped: card.picked()
    }
    HoverHandler {
        cursorShape: card.available ? Qt.PointingHandCursor : Qt.ArrowCursor
    }
}
