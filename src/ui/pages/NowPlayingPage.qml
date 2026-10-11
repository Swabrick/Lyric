import QtQuick
import Lyric.UI

PageFrame {
    title: ""
    hasSide: true

    EmptyState {
        anchors.centerIn: parent
        icon: "note"
        title: qsTr("Nothing playing")
    }

    sidePanels: [
        SidePanel {
            width: Theme.sidePanelWidth
            height: parent ? parent.height : 400
            title: qsTr("Up Next")
            EmptyState { anchors.centerIn: parent; icon: "playlists"; title: qsTr("Queue is empty") }
        }
    ]
}
