import QtQuick
import QtQuick.Controls

// A small toggle whose look follows `on`, so its state always comes from
// the backend rather than from its own clicks.
Rectangle {
    id: pill

    property string text
    property bool on: false
    property bool available: true
    signal clicked()

    implicitWidth: label.implicitWidth + 24
    implicitHeight: label.implicitHeight + 14
    radius: Math.min(4, theme.radius)
    color: on ? theme.accent : "transparent"
    border.color: on ? theme.accent : theme.colors.selection
    opacity: available ? 1 : 0.4

    Label {
        id: label
        anchors.centerIn: parent
        text: pill.text
        font.pixelSize: 13
        font.bold: pill.on
        color: pill.on ? theme.accentForeground : theme.foreground
    }
    TapHandler {
        enabled: pill.available
        onTapped: pill.clicked()
    }
    HoverHandler {
        cursorShape: pill.available ? Qt.PointingHandCursor : Qt.ArrowCursor
    }
}
