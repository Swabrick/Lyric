import QtQuick
import Lyric.UI

PageFrame {
    title: qsTr("Home")

    EmptyState {
        anchors.centerIn: parent
        icon: "home"
        title: qsTr("Nothing playing")
        message: qsTr("Pick something from your library and it will show up here, with its artwork and lyrics.")
    }

    sidePanels: [
        SidePanel {
            width: Theme.sidePanelWidth
            height: 220
            title: qsTr("Queue")
            EmptyState { anchors.centerIn: parent; icon: "playlists"; title: qsTr("Queue is empty") }
        }
    ]
}
