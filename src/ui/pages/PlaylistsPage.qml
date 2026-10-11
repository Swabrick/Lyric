import QtQuick
import Lyric.UI

PageFrame {
    title: qsTr("Playlists")
    hasSide: false

    EmptyState {
        anchors.centerIn: parent
        icon: "playlists"
        title: qsTr("No playlists yet")
        message: qsTr("Use the + next to Your Playlists to create one.")
    }
}
