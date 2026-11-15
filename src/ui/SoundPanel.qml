import QtQuick
import Lyric.UI

// Settings > Sound: an overview and four tabs (Output, Listening level, Bass Studio, Diagnostics).
Column {
    id: panel
    property var sound
    property bool active: false       // this section is the one shown
    property string tab: "overview"
    width: parent ? parent.width : 600
    spacing: 14

    // The live screens poll fast only while they are on screen.
    Binding { target: panel.sound; property: "watching"; value: panel.active && (panel.tab === "level" || panel.tab === "diagnostics"); when: panel.sound !== null && panel.sound !== undefined }
    onActiveChanged: if (active && sound) sound.refreshDevices()

    SegmentedControl {
        options: [{ value: "overview", text: qsTr("Overview") }, { value: "output", text: qsTr("Output") }, { value: "level", text: qsTr("Listening level") }, { value: "bass", text: qsTr("Bass Studio") }, { value: "diagnostics", text: qsTr("Diagnostics") }]
        current: panel.tab
        onPicked: (v) => panel.tab = v
    }

    // ---- Overview ----
    Column {
        width: parent.width
        spacing: 12
        visible: panel.tab === "overview"

        component Card: Rectangle {
            id: card
            property string title: ""
            property string text: ""
            property string detail: ""
            property string button: ""
            property string target: ""
            width: parent ? parent.width : 400
            height: cardBody.height + 32
            radius: 12
            color: Theme.sidePanelBg
            border.width: 1
            border.color: Theme.panelBorder
            Column {
                id: cardBody
                x: 18; y: 16
                width: parent.width - 36 - (cardButton.visible ? cardButton.width + 12 : 0)
                spacing: 4
                Text { text: card.title; color: Theme.textPrimary; font.family: Theme.fontFamily; font.pixelSize: 15; font.weight: Font.Medium }
                Text { width: parent.width; text: card.text; wrapMode: Text.WordWrap; color: Theme.textSecondary; font.family: Theme.fontFamily; font.pixelSize: 12 }
                Text { width: parent.width; visible: card.detail.length > 0; text: card.detail; wrapMode: Text.WordWrap; color: Theme.textTertiary; font.family: Theme.fontFamily; font.pixelSize: 12 }
            }
            PillButton {
                id: cardButton
                visible: card.button.length > 0
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                text: card.button
                onClicked: panel.tab = card.target
            }
        }

        Card {
            title: qsTr("Output")
            text: panel.sound ? panel.sound.routeSummary : ""
            detail: panel.sound && panel.sound.selectedDeviceId === "" ? qsTr("Following the system default.") : qsTr("Using the device you chose.")
            button: qsTr("Change"); target: "output"
        }
        Card {
            title: qsTr("Listening level")
            text: !panel.sound ? "" : panel.sound.levelMode === "off" ? qsTr("Track loudness balance is off.")
                  : qsTr("Track loudness balance: %1.").arg(panel.sound.levelMode.charAt(0).toUpperCase() + panel.sound.levelMode.slice(1))
            detail: panel.sound && panel.sound.levelStatus.hasSong && panel.sound.levelStatus.active && panel.sound.levelStatus.measured
                    ? qsTr("This song: %1 dB applied.").arg((panel.sound.levelStatus.appliedDb > 0 ? "+" : "") + panel.sound.levelStatus.appliedDb.toFixed(1)) : ""
            button: qsTr("Adjust"); target: "level"
        }
        Card {
            title: qsTr("Bass Studio")
            text: !panel.sound ? "" : panel.sound.bassEnabled ? qsTr("On: %1, %2%.").arg(panel.sound.bassCharacter.charAt(0).toUpperCase() + panel.sound.bassCharacter.slice(1)).arg(Math.round(panel.sound.bassIntensity * 100))
                  : qsTr("Off. The sound is left as it is.")
            button: qsTr("Open"); target: "bass"
        }
        Card {
            title: qsTr("Equalizer and crossfeed")
            text: qsTr("The 10-band equalizer and headphone crossfeed are in Playback settings. Automatic headroom keeps their boosts from clipping.")
            detail: panel.sound && panel.sound.autoHeadroom ? qsTr("Automatic headroom is on.") : qsTr("Automatic headroom is off.")
            button: qsTr("Headroom"); target: "level"
        }
        Card {
            title: qsTr("Diagnostics")
            text: qsTr("See the real format, buffering and limiter activity, and copy the details into a bug report.")
            button: qsTr("Open"); target: "diagnostics"
        }
    }

    SoundOutputSection { visible: panel.tab === "output"; sound: panel.sound }
    SoundLevelSection { visible: panel.tab === "level"; sound: panel.sound }
    SoundBassSection { visible: panel.tab === "bass"; sound: panel.sound }
    SoundDiagnosticsSection { visible: panel.tab === "diagnostics"; sound: panel.sound }
}
