import QtQuick
import Lyric.UI

PageFrame {
    id: root

    title: qsTr("Your Library")

    property string filter: "playlists"

    header: Row {
        spacing: 12
        Chip { text: qsTr("Playlists"); selected: root.filter === "playlists"; onClicked: root.filter = "playlists" }
        Chip { text: qsTr("Albums"); selected: root.filter === "albums"; onClicked: root.filter = "albums" }
        Chip { text: qsTr("Artists"); selected: root.filter === "artists"; onClicked: root.filter = "artists" }
        Chip { text: qsTr("Songs"); selected: root.filter === "songs"; onClicked: root.filter = "songs" }
        Chip { text: qsTr("Series"); selected: root.filter === "series"; onClicked: root.filter = "series" }
    }

    EmptyState {
        anchors.centerIn: parent
        icon: "library"
        title: qsTr("Your library is empty")
        message: qsTr("Songs, albums and series will appear here once you add a music folder.")
    }

    sidePanels: [
        SidePanel {
            width: Theme.sidePanelWidth
            height: 220
            title: qsTr("Recently Added")
            actionText: qsTr("See all")
            EmptyState { anchors.centerIn: parent; icon: "note"; title: qsTr("Nothing yet") }
        },
        SidePanel {
            width: Theme.sidePanelWidth
            height: 150
            title: qsTr("Your Artists")
            actionText: qsTr("See all")
            EmptyState { anchors.centerIn: parent; icon: "person"; title: qsTr("Nothing yet") }
        }
    ]
}
