import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// What can be done with a row in a list, as a menu: from the ⋯ button,
// which shows in mouse mode, or a right-click on the row in either mode.
// `actions` is called as the menu opens and gives
// [{text, run: function () {...}, enabled (optional)}], with null for a line.
Item {
    id: rowMenu
    property var actions: function () { return [] }
    // Before the menu opens: the row becomes the highlighted one.
    signal opening()

    implicitWidth: win.mouseMode ? 34 : 0
    implicitHeight: 30
    visible: win.mouseMode

    property var items: []

    function open(atPointer) {
        opening()
        items = actions().filter(function (a) { return a === null || a.text })
        if (items.filter(function (a) { return a !== null }).length === 0)
            return
        if (atPointer) menu.popup()
        else menu.popup(dots, dots.width - menu.width, dots.height)
    }

    ToolButton {
        id: dots
        objectName: "rowMenuButton"
        anchors.fill: parent
        text: "⋯"
        font.pixelSize: 18
        font.bold: true
        focusPolicy: Qt.NoFocus
        Material.roundedScale: theme.radius
        onClicked: rowMenu.open(false)
    }

    Menu {
        id: menu
        objectName: "rowMenu"
        Material.roundedScale: theme.radius
        background: Rectangle {
            implicitWidth: 240
            color: win.surface
            border.color: theme.colors.selection
            radius: Math.min(4, theme.radius)
        }
        Instantiator {
            model: rowMenu.items
            delegate: MenuItem {
                required property var modelData
                text: modelData ? modelData.text : ""
                height: modelData ? implicitHeight : 0
                visible: modelData !== null
                enabled: modelData !== null && modelData.enabled !== false
                onTriggered: if (modelData) modelData.run()
            }
            onObjectAdded: function (index, object) { menu.insertItem(index, object) }
            onObjectRemoved: function (index, object) { menu.removeItem(object) }
        }
    }
}
