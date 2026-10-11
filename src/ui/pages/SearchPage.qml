import QtQuick
import Lyric.UI

PageFrame {
    id: root

    property string query: ""
    property string filter: "all"

    title: query.length > 0 ? qsTr("Search results for \u201C%1\u201D").arg(query) : qsTr("Search")

    header: Row {
        spacing: 12
        Chip { text: qsTr("All"); selected: root.filter === "all"; onClicked: root.filter = "all" }
        Chip { text: qsTr("Songs"); selected: root.filter === "songs"; onClicked: root.filter = "songs" }
        Chip { text: qsTr("Artists"); selected: root.filter === "artists"; onClicked: root.filter = "artists" }
        Chip { text: qsTr("Albums"); selected: root.filter === "albums"; onClicked: root.filter = "albums" }
        Chip { text: qsTr("Playlists"); selected: root.filter === "playlists"; onClicked: root.filter = "playlists" }
    }

    EmptyState {
        anchors.centerIn: parent
        icon: "search"
        title: root.query.length > 0 ? qsTr("No results yet") : qsTr("Search your library")
        message: root.query.length > 0
                 ? qsTr("Matching songs, artists and albums will be listed here once your library has been scanned.")
                 : qsTr("Type in the search box above to find songs, artists and albums.")
    }

    sidePanels: [
        SidePanel {
            width: Theme.sidePanelWidth
            height: 230
            title: qsTr("Recent Searches")
            actionText: qsTr("Clear")
            EmptyState { anchors.centerIn: parent; icon: "search"; title: qsTr("No recent searches") }
        },
        SidePanel {
            width: Theme.sidePanelWidth
            height: 230
            title: qsTr("Most Played")
            EmptyState { anchors.centerIn: parent; icon: "note"; title: qsTr("Nothing played yet") }
        }
    ]
}
