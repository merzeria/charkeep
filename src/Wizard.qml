import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// A level-up in progress: where it is, the step itself, and the way on.
Item {
    id: wizard

    property alias loader: pageLoader
    readonly property bool busy: backend.loading.length > 0
    readonly property bool last: backend.step === backend.steps.length - 1

    function busyText() {
        const jobs = backend.loading
        if (jobs.indexOf("write") >= 0) return qsTr("Writing the sheet…")
        if (jobs.indexOf("plan") >= 0) return qsTr("Reading the class table…")
        if (jobs.indexOf("features") >= 0) return qsTr("Looking up the subclass…")
        if (jobs.length > 0) return qsTr("Fetching lists from the wiki…")
        return ""
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 16

        // A new character on its way to its starting level.
        Label {
            objectName: "buildingLine"
            Layout.fillWidth: true
            visible: backend.buildingTo > 0
            text: qsTr("New character: level %1 of %2").arg(backend.targetLevel).arg(backend.buildingTo)
            color: win.subtle
            wrapMode: Text.Wrap
        }

        // The steps, the current one marked.
        RowLayout {
            objectName: "stepBar"
            Layout.fillWidth: true
            spacing: 6

            Repeater {
                model: backend.steps
                delegate: Rectangle {
                    required property string modelData
                    required property int index
                    implicitWidth: stepLabel.implicitWidth + 24
                    implicitHeight: stepLabel.implicitHeight + 12
                    radius: Math.min(4, theme.radius)
                    color: index === backend.step ? theme.accent : index < backend.step ? theme.colors.selection : "transparent"
                    border.color: index === backend.step ? theme.accent : theme.colors.selection
                    Label {
                        id: stepLabel
                        anchors.centerIn: parent
                        text: (index < backend.step ? "✓ " : "") + win.stepTitle(modelData)
                        font.pixelSize: 13
                        font.bold: index === backend.step
                        color: index === backend.step ? theme.accentForeground : theme.foreground
                    }
                }
            }
            Item { Layout.fillWidth: true }
        }

        Loader {
            id: pageLoader
            objectName: "wizardPage"
            Layout.fillWidth: true
            Layout.fillHeight: true
            source: ({ "class": "StepClass.qml", skill: "StepSkill.qml", mastery: "StepMastery.qml", hp: "StepHp.qml", asi: "StepAbilities.qml", subclass: "StepSubclass.qml",
                       spells: "StepSpells.qml", review: "StepReview.qml" })[backend.stepName] || ""
        }

        // Until the plan arrives there is nothing to show but that it's coming.
        Label {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: backend.steps.length === 0
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: wizard.busy ? wizard.busyText() : qsTr("This level-up couldn't start.")
            color: win.subtle
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Button {
                objectName: "backButton"
                text: backend.step === 0 ? qsTr("Cancel") : qsTr("Back")
                flat: true
                enabled: backend.loading.indexOf("write") < 0
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: backend.back()
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                text: wizard.busyText()
                color: win.subtle
                elide: Text.ElideRight
            }
            Button {
                id: nextButton
                objectName: "nextButton"
                visible: backend.steps.length > 0
                text: wizard.last ? qsTr("Write level %1").arg(backend.targetLevel || backend.plan.to || 0) : qsTr("Next")
                highlighted: true
                enabled: backend.canGoOn
                Material.roundedScale: theme.radius
                focusPolicy: Qt.NoFocus
                onClicked: backend.next()
                contentItem: Label {
                    text: nextButton.text
                    font: nextButton.font
                    color: nextButton.enabled ? theme.accentForeground : win.subtle
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }
}
