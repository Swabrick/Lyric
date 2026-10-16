import QtQuick
import QtQuick.Window
import Lyric.UI

// Search results for what is typed in the top bar: songs, artists, albums.
PageFrame {
    id: page

    property var library
    property var player
    property string query: ""
    property string filter: "all"
    signal searchRequested(string text)   // e.g. a recent search was clicked

    readonly property bool hasQuery: query.trim().length > 0
    readonly property int songCount: library ? library.searchSongs.count : 0
    readonly property int artistCount: library ? library.searchArtists.count : 0
    readonly property int albumCount: library ? library.searchAlbums.count : 0
    readonly property bool anyResults: songCount + artistCount + albumCount > 0

    title: hasQuery ? qsTr("Search results for \u201C%1\u201D").arg(query.trim()) : qsTr("Search")

    header: Row {
        spacing: 12
        Chip { text: qsTr("All"); selected: page.filter === "all"; onClicked: page.filter = "all" }
        Chip { text: qsTr("Songs"); selected: page.filter === "songs"; onClicked: page.filter = "songs" }
        Chip { text: qsTr("Artists"); selected: page.filter === "artists"; onClicked: page.filter = "artists" }
        Chip { text: qsTr("Albums"); selected: page.filter === "albums"; onClicked: page.filter = "albums" }
    }

    EmptyState {
        anchors.centerIn: parent
        visible: !page.hasQuery || !page.anyResults
        icon: "search"
        title: !page.hasQuery ? qsTr("Search your library") : qsTr("No results")
        message: !page.hasQuery ? qsTr("Type in the search box above to find songs, artists and albums.")
                                : qsTr("Nothing in your library matches \u201C%1\u201D.").arg(page.query.trim())
    }

    Flickable {
        anchors.fill: parent
        visible: page.hasQuery && page.anyResults
        contentHeight: results.height + 10
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: results
            width: parent.width
            spacing: 10

            // ---- Songs ----
            Item {
                visible: page.songCount > 0 && (page.filter === "all" || page.filter === "songs")
                width: parent.width
                height: visible ? 26 : 0
                Text {
                    text: qsTr("Songs")
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.Medium
                }
                Row {
                    visible: page.filter === "all" && page.songCount > 4
                    anchors.right: parent.right
                    spacing: 4
                    Text { text: qsTr("See all"); color: Theme.textSecondary; font.family: Theme.fontFamily; font.pixelSize: 12 }
                    Icon { name: "arrowRight"; size: 13; color: Theme.textSecondary; anchors.verticalCenter: parent.verticalCenter }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: page.filter = "songs" }
                }
            }
            ListView {
                id: songs
                visible: page.songCount > 0 && (page.filter === "all" || page.filter === "songs")
                width: parent.width
                // "All" shows the first few; "Songs" shows them all and scrolls the page.
                height: visible ? (page.filter === "all" ? Math.min(count, 4) : count) * 54 : 0
                interactive: false
                clip: true
                spacing: 2
                model: page.library ? page.library.searchSongs : null
                delegate: TrackRow {
                    required property int index
                    required property var model
                    width: songs.width
                    path: model.path
                    title: model.title
                    artist: model.artist
                    album: model.album
                    durationText: model.durationText
                    cover: model.cover
                    liked: model.liked
                    current: page.player && page.player.currentPath === model.path
                    onActivated: { page.library.commitSearch(page.query); page.library.playModelRow(songs.model, index) }
                }
            }

            // ---- Artists ----
            Item {
                visible: page.artistCount > 0 && (page.filter === "all" || page.filter === "artists")
                width: parent.width
                height: visible ? 26 : 0
                Text {
                    text: qsTr("Artists")
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.Medium
                }
            }
            ListView {
                id: artists
                visible: page.artistCount > 0 && (page.filter === "all" || page.filter === "artists")
                width: parent.width
                height: visible ? 136 : 0
                orientation: ListView.Horizontal
                spacing: 12
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: page.library ? page.library.searchArtists : null
                delegate: ArtistBubble {
                    required property var model
                    width: 112
                    diameter: 84
                    cover: model.cover
                    name: model.name
                    subtitle: model.subtitle
                    onClicked: { page.library.commitSearch(page.query); page.library.openArtist(model.name); App.navigate("library") }
                }
            }

            // ---- Albums ----
            Item {
                visible: page.albumCount > 0 && (page.filter === "all" || page.filter === "albums")
                width: parent.width
                height: visible ? 26 : 0
                Text {
                    text: qsTr("Albums")
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.Medium
                }
            }
            ListView {
                id: albums
                visible: page.albumCount > 0 && (page.filter === "all" || page.filter === "albums")
                width: parent.width
                height: visible ? 160 : 0
                orientation: ListView.Horizontal
                spacing: 16
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: page.library ? page.library.searchAlbums : null
                delegate: MediaCard {
                    required property var model
                    width: 138
                    artHeight: 90
                    cover: model.cover
                    title: model.album
                    subtitle: model.artist
                    onClicked: { page.library.commitSearch(page.query); page.library.openAlbum(model.album, model.artist); App.navigate("library") }
                    onPlayClicked: page.library.playAlbum(model.album, model.artist, false)
                }
            }
        }
    }

    sidePanels: [
        SidePanel {
            width: Theme.sidePanelWidth
            height: 240
            icon: "tempo"
            title: qsTr("Recent Searches")
            actionText: qsTr("Clear")
            onActionClicked: page.library.clearSearchHistory()

            ListView {
                id: recent
                anchors.fill: parent
                interactive: false
                clip: true
                spacing: 2
                model: page.library ? page.library.recentSearches : null
                delegate: Rectangle {
                    required property var model
                    width: recent.width
                    height: 34
                    radius: 8
                    color: rowHover.hovered ? Qt.rgba(1, 1, 1, 0.06) : "transparent"
                    Icon { x: 4; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 15; color: Theme.textSecondary }
                    Text {
                        x: 30
                        width: parent.width - 36
                        anchors.verticalCenter: parent.verticalCenter
                        text: model.text
                        elide: Text.ElideRight
                        color: Theme.textPrimary
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                    }
                    HoverHandler { id: rowHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: page.searchRequested(model.text) }
                }
            }
            Text {
                visible: recent.count === 0
                anchors.centerIn: parent
                text: qsTr("No recent searches")
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }
        },
        SidePanel {
            width: Theme.sidePanelWidth
            height: 300
            icon: "energy"
            title: qsTr("Most Played")

            ListView {
                id: most
                anchors.fill: parent
                interactive: false
                clip: true
                spacing: 2
                model: page.library ? page.library.mostPlayed : null
                delegate: CompactTrackRow {
                    required property int index
                    required property var model
                    width: most.width
                    visible: index < 5
                    height: index < 5 ? 48 : 0
                    number: model.number
                    cover: model.cover
                    title: model.title
                    subtitle: model.plays === 1 ? qsTr("1 play") : qsTr("%1 plays").arg(model.plays)
                    showChevron: true
                    onClicked: page.library.playModelRow(most.model, index)
                }
            }
            Text {
                visible: most.count === 0
                anchors.centerIn: parent
                text: qsTr("Nothing played yet")
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }
        }
    ]
}
