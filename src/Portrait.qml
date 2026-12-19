import QtQuick

// A character's portrait on a disc: the token the app cut from their
// picture (already round, its corners transparent), or the first letters of
// their name. A true circle, whatever the theme's rounding.
Item {
    id: portrait

    property string name: ""
    // A file URL, or "" for the name's letters.
    property string source: ""
    property real size: 36
    // The disc behind the letters.
    property color tint: theme.accent

    readonly property bool pictured: picture.status === Image.Ready

    implicitWidth: size
    implicitHeight: size

    function initials(text) {
        const words = String(text).trim().split(/\s+/).filter(function (w) { return w.length > 0 })
        if (words.length === 0)
            return "?"
        const letters = String(words[0]).charAt(0) + (words.length > 1 ? String(words[words.length - 1]).charAt(0) : "")
        return String(letters).toLocaleUpperCase()
    }

    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: Qt.tint(theme.background, Qt.rgba(portrait.tint.r, portrait.tint.g, portrait.tint.b, 0.28))
        visible: !portrait.pictured

        Text {
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: portrait.initials(portrait.name)
            color: theme.foreground
            font.pixelSize: Math.round(portrait.size * 0.38)
            font.bold: true
        }
    }

    Image {
        id: picture
        anchors.fill: parent
        source: portrait.source
        autoTransform: true   // upright, as a phone photo's EXIF says
        sourceSize.width: Math.ceil(portrait.size * Screen.devicePixelRatio)
        sourceSize.height: Math.ceil(portrait.size * Screen.devicePixelRatio)
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        smooth: true
        mipmap: true
    }
}
