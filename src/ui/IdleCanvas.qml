import QtQuick
import Lyric.UI

// The idle screen: after a quiet spell while music plays the app fades to a
// dark canvas with a live spectrum (cava-style bars, mirrored around the
// middle) and a slow starfield that speeds up with the music. Any key press
// or mouse movement brings the app back (InputIdleTracker sees to that).
Item {
    id: root

    property var player
    property bool shown: false

    anchors.fill: parent
    opacity: shown ? 1 : 0
    visible: opacity > 0.01
    z: 900
    Behavior on opacity { NumberAnimation { duration: 600; easing.type: Easing.InOutQuad } }

    readonly property bool hasPalette: player ? player.hasPalette : false
    readonly property color tintA: hasPalette ? player.palette[0] : "#B9774A"
    readonly property color tintB: hasPalette ? player.palette[Math.min(2, player.palette.length - 1)] : Theme.accentBright

    // Near-black, with a faint glow from the artwork's colours.
    Rectangle {
        anchors.fill: parent
        color: "#05070A"
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "transparent" }
            GradientStop { position: 1.0; color: Qt.rgba(root.tintA.r, root.tintA.g, root.tintA.b, 0.16 + 0.22 * spectrum.level) }
        }
    }

    SpectrumItem {
        id: spectrum
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.margins: 40
        height: Math.min(parent.height * 0.62, 520)
        source: root.player
        active: root.visible
        style: "mirror"
        stars: true
        barCount: Math.max(24, Math.min(96, Math.round(width / 16)))
        colorLow: root.tintA
        colorHigh: root.tintB
    }
    // What is playing, small and quiet in the corner.
    Column {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 36
        spacing: 3
        opacity: 0.8
        Text {
            text: root.player ? root.player.title : ""
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 18
            font.weight: Font.Light
        }
        Text {
            text: root.player ? root.player.artist : ""
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 13
        }
    }
    Text {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 36
        text: qsTr("Move the mouse or press a key to return")
        color: Theme.textTertiary
        opacity: 0.45
        font.family: Theme.fontFamily
        font.pixelSize: 12
    }

    // Hide the pointer while idle.
    HoverHandler { cursorShape: Qt.BlankCursor }
}
