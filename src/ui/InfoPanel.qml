import QtQuick

// "Now Playing" card in the right-hand column: tempo, key, energy, mood and genre of the track.
Panel {
    id: root

    property var player
    readonly property bool ready: player ? player.analysisState === "ready" : false
    readonly property bool pending: player ? player.analysisState === "pending" : false

    fill: Theme.sidePanelBg
    implicitHeight: 206

    Row {
        x: 16
        y: 28 - height / 2
        spacing: 8
        Icon { name: "bars"; size: 16; color: Theme.accent; anchors.verticalCenter: parent.verticalCenter }
        Text {
            text: qsTr("Now Playing")
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 15
            font.weight: Font.Medium
        }
    }

    Rectangle { x: 16; y: 49; width: parent.width - 32; height: 1; color: Theme.hairline }

    component StatRow: Item {
        property string icon
        property string label
        property string value
        property bool showWave: false
        x: 16
        width: root.width - 32
        height: 24

        Icon { name: parent.icon; size: 16; color: Theme.textSecondary; anchors.verticalCenter: parent.verticalCenter }
        Text {
            x: 26
            anchors.verticalCenter: parent.verticalCenter
            text: parent.label
            color: Theme.textSecondary
            font.family: Theme.fontFamily
            font.pixelSize: Math.round(12.5)
        }
        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Icon {
                visible: parent.parent.showWave
                name: "waveform"
                size: 18
                color: Theme.accent
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                text: parent.parent.value
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: Math.round(12.5)
                font.weight: Font.Medium
            }
        }
    }

    StatRow {
        y: 69 - height / 2
        icon: "tempo"
        label: qsTr("Tempo")
        value: root.ready ? (root.player.bpm > 0 ? root.player.bpm + " BPM" : "\u2014") : (root.pending ? "\u2026" : "\u2014")
    }
    StatRow {
        y: 97 - height / 2
        icon: "key"
        label: qsTr("Key")
        value: root.ready && root.player.keyName.length > 0 ? root.player.keyName : (root.pending ? "\u2026" : "\u2014")
    }
    StatRow {
        y: 125 - height / 2
        icon: "energy"
        label: qsTr("Energy")
        showWave: root.ready
        value: root.ready ? Math.round(root.player.energy) + "/10" : (root.pending ? "\u2026" : "\u2014")
    }
    StatRow {
        y: 153 - height / 2
        icon: "waveform"
        label: qsTr("Mood")
        value: root.ready && root.player.mood.length > 0 ? root.player.mood : (root.pending ? "\u2026" : "\u2014")
    }
    StatRow {
        y: 181 - height / 2
        icon: "note"
        label: qsTr("Genre")
        value: root.player && root.player.genre.length > 0 ? root.player.genre : "\u2014"
    }
}
