import QtQuick

// The slim player bar at the bottom of every screen except Home and Now
// Playing: what is playing, transport, progress and volume. Clicking the song
// opens the full Now Playing screen.
Panel {
    id: root

    property var player
    signal openRequested()

    height: 72
    fill: Theme.sidePanelBg

    // ---- Song ----
    Item {
        id: song
        x: 14
        width: Math.max(180, parent.width * 0.27)
        height: parent.height

        Rectangle {
            id: thumb
            anchors.verticalCenter: parent.verticalCenter
            width: 46
            height: 46
            radius: Theme.thumbRadius
            color: "#1B1718"
            clip: true
            Icon { anchors.centerIn: parent; name: "note"; size: 18; color: Theme.accent; opacity: 0.5; visible: art.status !== Image.Ready }
            Image {
                id: art
                anchors.fill: parent
                source: root.player && root.player.coverUrl.toString().length > 0 ? root.player.coverUrl + "?round=10" : ""
                sourceSize: Qt.size(92, 92)
                asynchronous: true
                cache: false
            }
        }
        Column {
            anchors.left: thumb.right
            anchors.leftMargin: 12
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text {
                width: parent.width
                text: root.player ? root.player.title : ""
                elide: Text.ElideRight
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 13
                font.weight: Font.Medium
            }
            Text {
                width: parent.width
                text: root.player ? root.player.artist + (root.player.onlineMode ? "  \u2022  " + qsTr("Online") : "") : ""
                elide: Text.ElideRight
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 11
            }
        }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: root.openRequested() }
    }

    // ---- Transport and progress ----
    Item {
        id: centre
        x: song.x + song.width + 10
        width: parent.width - x - volume.width - 36
        height: parent.height

        Row {
            id: buttons
            anchors.horizontalCenter: parent.horizontalCenter
            y: 6
            spacing: 6
            ModeButton { player: root.player; kind: "shuffle"; size: 32; iconSize: 17 }
            TransportButton { size: 32; iconSize: 18; icon: "previous"; filledIcon: true; onClicked: root.player.previous() }
            TransportButton {
                big: true
                size: 38
                iconSize: 19
                icon: root.player && root.player.playing ? "pause" : "play"
                filledIcon: true
                onClicked: root.player.togglePlay()
            }
            TransportButton { size: 32; iconSize: 18; icon: "next"; filledIcon: true; onClicked: root.player.next() }
            ModeButton { player: root.player; kind: "repeat"; size: 32; iconSize: 17 }
        }

        Text {
            x: 0
            y: 48
            text: Format.time(seek.shown)
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 11
        }
        SeekBar {
            id: seek
            x: 40
            y: 44
            width: parent.width - 80
            value: root.player ? root.player.position : 0
            maximum: root.player ? root.player.duration : 0
            fillColor: Theme.accentBright
            onSeekRequested: (s) => root.player.seek(s)
        }
        Text {
            x: parent.width - width
            y: 48
            text: root.player && root.player.duration > 0 ? Format.time(root.player.duration) : ""
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 11
        }
    }

    VolumeSlider {
        id: volume
        anchors.right: parent.right
        anchors.rightMargin: 18
        anchors.verticalCenter: parent.verticalCenter
        width: 130
        value: root.player ? root.player.volume : 1
        onMoved: (v) => root.player.volume = v
    }
}
