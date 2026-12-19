import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The character's pictures, over the window (V): the full picture large,
// and beside it the portrait with the circle the app crops for the lists
// and the bar plugin. Drag the circle to move it, scroll to size it. A file
// dropped on either side becomes that picture.
Popup {
    id: view
    objectName: "pictureView"

    readonly property var character: backend.character
    readonly property var pictures: character.pictures || ({})
    readonly property string full: pictures.full || ""
    readonly property string portrait: pictures.portrait || ""
    // The crop shown while it's being moved; saved when the moving stops.
    property real cropX: 0.5
    property real cropY: 0.4
    property real cropSize: 0.8

    function syncCrop() {
        const c = pictures.crop || {}
        cropX = c.x !== undefined ? c.x : 0.5
        cropY = c.y !== undefined ? c.y : 0.4
        cropSize = c.size !== undefined ? c.size : 0.8
    }
    onPicturesChanged: if (!saveCrop.running) syncCrop()
    onOpened: {
        syncCrop()
        notesField.text = pictures.notes || ""
        styleField.text = pictures.style || ""
        copied = ""
        backend.loadAppearance()
    }
    // Notes typed and not yet saved go with the popup.
    onClosed: if (saveNotes.running) { saveNotes.stop(); saveNotes.triggered() }

    // Which prompt was just copied, for a moment's confirmation.
    property string copied: ""
    // The side shows the pictures, or the prompt for making one.
    property string tab: "pictures"

    Timer {
        id: saveNotes
        interval: 600
        onTriggered: backend.setPictureNotes(notesField.text, styleField.text)
    }
    Timer {
        id: copiedFade
        interval: 2500
        onTriggered: view.copied = ""
    }

    parent: Overlay.overlay
    x: 32
    y: 32
    width: parent ? parent.width - 64 : 800
    height: parent ? parent.height - 64 : 600
    modal: true
    focus: true
    padding: 24
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        radius: theme.radius
    }

    Timer {
        id: saveCrop
        interval: 350
        onTriggered: backend.setPortraitCrop(view.cropX, view.cropY, view.cropSize)
    }

    RowLayout {
        anchors.fill: parent
        spacing: 24
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        // The full picture, or where to put one.
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: theme.radius
            color: fullDrop.containsDrag ? theme.colors.selection : win.surface

            Image {
                id: fullImage
                objectName: "fullPicture"
                anchors.fill: parent
                anchors.margins: 8
                source: view.full
                autoTransform: true   // upright, as a phone photo's EXIF says
                sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
                sourceSize.height: Math.ceil(height * Screen.devicePixelRatio)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                smooth: true
                visible: view.full !== ""
            }
            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 360)
                visible: view.full === ""
                spacing: 12
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("A picture of %1 from head to toe, to show the table.").arg(view.character.name || "")
                    textFormat: Text.PlainText
                    color: win.subtle
                }
                Button {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Choose a full picture…")
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: backend.choosePicture("full")
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("or drop one here")
                    color: win.subtle
                    font.pixelSize: 12
                }
            }
            DropArea {
                id: fullDrop
                anchors.fill: parent
                keys: ["text/uri-list"]
                onDropped: function (drop) {
                    if (drop.hasUrls)
                        backend.setPicture("full", drop.urls[0])
                }
            }
        }

        // The portrait and its crop, then what to do with the pictures.
        ColumnLayout {
            Layout.preferredWidth: 340
            Layout.maximumWidth: 340
            Layout.fillHeight: true
            spacing: 12

        ScrollView {
            id: side
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                width: side.availableWidth
                spacing: 12

                Label {
                    text: view.character.name || ""
                    textFormat: Text.PlainText
                    font.pixelSize: 24
                    font.bold: true
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                RowLayout {
                    spacing: 8
                    Pill {
                        objectName: "picturesTab"
                        text: qsTr("Pictures")
                        on: view.tab === "pictures"
                        onClicked: view.tab = "pictures"
                    }
                    Pill {
                        objectName: "promptTab"
                        text: qsTr("Prompt")
                        on: view.tab === "prompt"
                        onClicked: view.tab = "prompt"
                    }
                }

                ColumnLayout {
                Layout.fillWidth: true
                spacing: 12
                visible: view.tab === "pictures"

                Label {
                    text: qsTr("Portrait")
                    font.bold: true
                }

                // The picture the circle is cut from: the portrait, or the
                // full picture while there's no portrait.
                Rectangle {
                    id: cropBox
                    Layout.fillWidth: true
                    Layout.preferredHeight: 300
                    radius: theme.radius
                    color: portraitDrop.containsDrag ? theme.colors.selection : win.surface

                    readonly property string source: view.portrait !== "" ? view.portrait : view.full

                    Image {
                        id: cropImage
                        objectName: "cropPicture"
                        anchors.fill: parent
                        anchors.margins: 8
                        source: cropBox.source
                        autoTransform: true   // as makeToken reads it
                        sourceSize.width: Math.ceil(width * Screen.devicePixelRatio)
                        sourceSize.height: Math.ceil(height * Screen.devicePixelRatio)
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        smooth: true
                        visible: cropBox.source !== ""

                        // Where the picture is drawn inside the image item.
                        readonly property real paintedLeft: (width - paintedWidth) / 2
                        readonly property real paintedTop: (height - paintedHeight) / 2
                        readonly property real side: view.cropSize * Math.min(paintedWidth, paintedHeight)

                        // The circle: the token's square, as it will look.
                        Rectangle {
                            visible: cropImage.status === Image.Ready
                            width: cropImage.side
                            height: cropImage.side
                            radius: width / 2
                            x: cropImage.paintedLeft + view.cropX * cropImage.paintedWidth - width / 2
                            y: cropImage.paintedTop + view.cropY * cropImage.paintedHeight - height / 2
                            color: "transparent"
                            border.color: theme.accent
                            border.width: 3
                        }

                        MouseArea {
                            anchors.fill: parent
                            enabled: cropImage.status === Image.Ready
                            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                            preventStealing: true
                            function place(mouse) {
                                const w = cropImage.paintedWidth, h = cropImage.paintedHeight
                                if (w <= 0 || h <= 0)
                                    return
                                // The square stays on the picture.
                                const hw = cropImage.side / 2 / w, hh = cropImage.side / 2 / h
                                view.cropX = Math.max(hw, Math.min(1 - hw, (mouse.x - cropImage.paintedLeft) / w))
                                view.cropY = Math.max(hh, Math.min(1 - hh, (mouse.y - cropImage.paintedTop) / h))
                            }
                            onPressed: function (mouse) { saveCrop.stop(); place(mouse) }
                            onPositionChanged: function (mouse) { if (pressed) place(mouse) }
                            onReleased: saveCrop.restart()
                            onWheel: function (wheel) {
                                const step = wheel.angleDelta.y > 0 ? 0.95 : 1.05
                                view.cropSize = Math.max(0.15, Math.min(1, view.cropSize * step))
                                saveCrop.restart()
                            }
                        }
                    }
                    ColumnLayout {
                        anchors.centerIn: parent
                        width: parent.width - 48
                        visible: cropBox.source === ""
                        spacing: 8
                        Portrait {
                            Layout.alignment: Qt.AlignHCenter
                            size: 96
                            name: view.character.name || ""
                        }
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: qsTr("No portrait yet: the lists show initials. Drop a picture here, or choose one below.")
                            color: win.subtle
                            font.pixelSize: 12
                        }
                    }
                    DropArea {
                        id: portraitDrop
                        anchors.fill: parent
                        keys: ["text/uri-list"]
                        onDropped: function (drop) {
                            if (drop.hasUrls)
                                backend.setPicture("portrait", drop.urls[0])
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: cropBox.source !== ""
                    spacing: 12
                    Portrait {
                        size: 56
                        name: view.character.name || ""
                        source: view.pictures.token || ""
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("Drag the circle to move it, scroll to make it bigger or smaller.")
                        color: win.subtle
                        font.pixelSize: 12
                    }
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 8
                    Button {
                        objectName: "choosePortrait"
                        text: view.portrait !== "" ? qsTr("Another portrait…") : qsTr("Choose a portrait…")
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.choosePicture("portrait")
                    }
                    Button {
                        text: view.full !== "" ? qsTr("Another full picture…") : qsTr("Choose a full picture…")
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.choosePicture("full")
                    }
                    Button {
                        visible: view.portrait !== ""
                        text: qsTr("Remove the portrait")
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.removePicture("portrait")
                    }
                    Button {
                        visible: view.full !== ""
                        text: qsTr("Remove the full picture")
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: backend.removePicture("full")
                    }
                    Button {
                        objectName: "makeCardButton"
                        text: (qsTr("Printable card") + win.hint("print"))
                        flat: true
                        enabled: backend.loading.indexOf("card") < 0
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: { view.close(); backend.makeCard() }
                    }
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Copies are kept in the pictures folder beside the character list; your files stay where they are.")
                    color: win.subtle
                    font.pixelSize: 12
                }

                }

                // A prompt for any image generator, from what the app knows,
                // with the user's own changes.
                ColumnLayout {
                Layout.fillWidth: true
                spacing: 12
                visible: view.tab === "prompt"

                Label {
                    text: qsTr("Prompt for an image generator")
                    font.bold: true
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Made from the species, class, sheet and gear; new armour shows up by itself. Add what changes, such as a lost arm or a scar.")
                    color: win.subtle
                    font.pixelSize: 12
                }
                TextArea {
                    id: notesField
                    objectName: "pictureNotes"
                    Layout.fillWidth: true
                    Layout.minimumHeight: 72
                    wrapMode: TextEdit.Wrap
                    placeholderText: qsTr("Changes and details")
                    Material.roundedScale: theme.radius
                    onTextChanged: if (activeFocus) saveNotes.restart()
                }
                TextField {
                    id: styleField
                    objectName: "pictureStyle"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Style: %1").arg(backend.defaultPictureStyle)
                    Material.roundedScale: theme.radius
                    onTextEdited: saveNotes.restart()
                }
                Label {
                    objectName: "promptPreview"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: backend.picturePrompts.full || ""
                    color: win.subtle
                    font.pixelSize: 12
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 8
                    Button {
                        objectName: "copyPortraitPrompt"
                        text: view.copied === "portrait" ? qsTr("Copied") : qsTr("Copy portrait prompt")
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: {
                            if (saveNotes.running) { saveNotes.stop(); saveNotes.triggered() }
                            backend.copyText(backend.picturePrompts.portrait || "")
                            view.copied = "portrait"
                            copiedFade.restart()
                        }
                    }
                    Button {
                        objectName: "copyFullPrompt"
                        text: view.copied === "full" ? qsTr("Copied") : qsTr("Copy full-body prompt")
                        flat: true
                        Material.roundedScale: theme.radius
                        focusPolicy: Qt.NoFocus
                        onClicked: {
                            if (saveNotes.running) { saveNotes.stop(); saveNotes.triggered() }
                            backend.copyText(backend.picturePrompts.full || "")
                            view.copied = "full"
                            copiedFade.restart()
                        }
                    }
                }
                }
            }
        }
            Button {
                Layout.alignment: Qt.AlignRight
                text: (qsTr("Close") + win.fixedHint("Esc"))
                flat: true
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: view.close()
            }
        }
    }
}
