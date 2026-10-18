import QtQuick
import Lyric.UI

// Home: what is playing - the big card on the left, tempo/key/energy and the
// queue on the right. With nothing playing it explains how to start.
Item {
    id: root

    property var player
    property var library
    readonly property bool hasTrack: player ? player.hasTrack : false

    Row {
        anchors.fill: parent
        spacing: Theme.gutter

        Panel {
            width: parent.width - Theme.sidePanelWidth - Theme.gutter
            height: parent.height
            clip: true

            NowPlayingCard {
                anchors.fill: parent
                visible: root.hasTrack
                player: root.player
                library: root.library
            }

            Column {
                visible: !root.hasTrack
                anchors.centerIn: parent
                spacing: 18

                EmptyState {
                    anchors.horizontalCenter: parent.horizontalCenter
                    icon: "home"
                    title: qsTr("Nothing playing")
                    message: qsTr("Drop songs or a folder here to play them. Your library will fill in once you add a music folder.")
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: root.player && root.player.notice.length > 0
                    width: 360
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: root.player ? root.player.notice : ""
                    color: Theme.accentBright
                    font.family: Theme.fontFamily
                    font.pixelSize: Math.round(Theme.fontSmall)
                }
            }
        }

        Column {
            width: Theme.sidePanelWidth
            height: parent.height
            spacing: 12

            InfoPanel {
                id: info
                width: parent.width
                height: 150
                player: root.player
            }
            QueuePanel {
                width: parent.width
                height: parent.height - info.height - discover.height - 24 + (discover.visible ? 0 : discover.height + 12)
                player: root.player
            }
            DiscoverCard {
                id: discover
                width: parent.width
                height: visible ? 112 : 0
                player: root.player
                library: root.library
            }
        }
    }
}
