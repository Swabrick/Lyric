import QtQuick
import QtQuick.Window
import Lyric.UI

// Your Library: an overview (recently played, mixes made from your own music),
// all albums, all artists, all songs - and album / artist pages.
PageFrame {
    id: page

    property var library
    property var player
    property var series
    property var video
    property string filter: "overview"
    // What the search box holds; it narrows the list on this tab (or the open album / artist).
    property string query: ""
    readonly property string searchHint: detailOpen ? qsTr("Search in %1").arg(library ? library.detailTitle : "")
        : (filter === "albums" ? qsTr("Search albums")
        : (filter === "artists" ? qsTr("Search artists")
        : (filter === "songs" ? qsTr("Search songs")
        : (filter === "series" ? qsTr("Search shows") : qsTr("Search playlists and mixes")))))

    readonly property bool detailOpen: library ? (library.detailKind === "album" || library.detailKind === "artist") : false
    readonly property bool hasMusic: library ? library.hasMusic : false

    title: detailOpen ? "" : qsTr("Your Library")

    Binding { target: page.library ? page.library.albums : null; property: "filterText"; value: page.query; when: page.visible && !page.detailOpen && page.filter === "albums"; restoreMode: Binding.RestoreNone }
    Binding { target: page.library ? page.library.artists : null; property: "filterText"; value: page.query; when: page.visible && !page.detailOpen && page.filter === "artists"; restoreMode: Binding.RestoreNone }
    Binding { target: page.library ? page.library.songs : null; property: "filterText"; value: page.query; when: page.visible && !page.detailOpen && page.filter === "songs"; restoreMode: Binding.RestoreNone }
    Binding { target: page.library ? page.library.recentlyPlayed : null; property: "filterText"; value: page.query; when: page.visible && !page.detailOpen && page.filter === "overview"; restoreMode: Binding.RestoreNone }
    Binding { target: page.library ? page.library.mixes : null; property: "filterText"; value: page.query; when: page.visible && !page.detailOpen && page.filter === "overview"; restoreMode: Binding.RestoreNone }

    header: Row {
        spacing: 12
        height: page.detailOpen ? 0 : implicitHeight
        visible: !page.detailOpen
        Chip { text: qsTr("Playlists"); selected: page.filter === "overview"; onClicked: page.filter = "overview" }
        Chip { text: qsTr("Albums"); selected: page.filter === "albums"; onClicked: page.filter = "albums" }
        Chip { text: qsTr("Artists"); selected: page.filter === "artists"; onClicked: page.filter = "artists" }
        Chip { text: qsTr("Songs"); selected: page.filter === "songs"; onClicked: page.filter = "songs" }
        Chip { text: qsTr("Series"); selected: page.filter === "series"; onClicked: page.filter = "series" }
    }

    // ---- Album / artist page ----
    DetailView {
        anchors.fill: parent
        visible: page.detailOpen
        library: page.library
        player: page.player
        query: page.query
        onBackRequested: page.library.closeDetail()
    }

    // ---- Nothing in the library yet ----
    Column {
        anchors.centerIn: parent
        visible: !page.detailOpen && !page.hasMusic && page.filter !== "series"
        spacing: 20
        EmptyState {
            anchors.horizontalCenter: parent.horizontalCenter
            icon: "library"
            title: qsTr("Your library is empty")
            message: qsTr("Add the folder where your music lives and it will be scanned in the background.")
        }
        PillButton {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Add music folder")
            icon: "folder"
            primary: true
            onClicked: App.addMusicFolder()
        }
    }

    // ---- Overview: recently played + made for you ----
    Flickable {
        anchors.fill: parent
        visible: !page.detailOpen && page.hasMusic && page.filter === "overview"
        contentHeight: overview.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: overview
            width: parent.width
            topPadding: 18
            spacing: 22

            Item {
                width: parent.width
                height: 22
                Text {
                    text: qsTr("Recently Played")
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.Medium
                }
            }
            ListView {
                id: recent
                width: parent.width
                height: 182
                orientation: ListView.Horizontal
                spacing: 16
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: page.library ? page.library.recentlyPlayed : null
                delegate: MediaCard {
                    required property int index
                    required property var model
                    cover: model.cover
                    title: model.title
                    subtitle: model.artist
                    onClicked: page.library.playModelRow(recent.model, index)
                    onPlayClicked: page.library.playModelRow(recent.model, index)
                }
                Text {
                    visible: recent.count === 0
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Play something and it will show up here.")
                    color: Theme.textTertiary
                    font.family: Theme.fontFamily
                    font.pixelSize: 13
                }
            }

            Item {
                width: parent.width
                height: 22
                Text {
                    text: qsTr("Made for You")
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.Medium
                }
            }
            ListView {
                id: mixes
                width: parent.width
                height: 168
                orientation: ListView.Horizontal
                spacing: 20
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: page.library ? page.library.mixes : null
                delegate: WideCard {
                    required property var model
                    cover: model.cover
                    title: model.title
                    subtitle: model.subtitle
                    onClicked: page.library.playMix(model.kind)
                }
            }
        }
    }

    // ---- Albums ----
    GridView {
        id: albumGrid
        anchors.fill: parent
        visible: !page.detailOpen && page.hasMusic && page.filter === "albums"
        clip: true
        cellWidth: 138
        cellHeight: 196
        boundsBehavior: Flickable.StopAtBounds
        model: page.library ? page.library.albums : null
        delegate: Item {
            required property var model
            width: albumGrid.cellWidth
            height: albumGrid.cellHeight
            MediaCard {
                width: 122
                cover: parent.model.cover
                title: parent.model.album
                subtitle: parent.model.subtitle
                onClicked: page.library.openAlbum(parent.model.album, parent.model.artist)
                onPlayClicked: page.library.playAlbum(parent.model.album, parent.model.artist, false)
            }
        }
    }

    // ---- Artists ----
    GridView {
        id: artistGrid
        anchors.fill: parent
        visible: !page.detailOpen && page.hasMusic && page.filter === "artists"
        clip: true
        cellWidth: 128
        cellHeight: 156
        boundsBehavior: Flickable.StopAtBounds
        model: page.library ? page.library.artists : null
        delegate: Item {
            required property var model
            width: artistGrid.cellWidth
            height: artistGrid.cellHeight
            ArtistBubble {
                width: 112
                diameter: 92
                cover: parent.model.cover
                name: parent.model.name
                subtitle: parent.model.subtitle
                onClicked: page.library.openArtist(parent.model.name)
            }
        }
    }

    // ---- Songs ----
    ListView {
        id: songList
        anchors.fill: parent
        visible: !page.detailOpen && page.hasMusic && page.filter === "songs"
        clip: true
        spacing: 2
        boundsBehavior: Flickable.StopAtBounds
        model: page.library ? page.library.songs : null
        delegate: TrackRow {
            required property int index
            required property var model
            width: songList.width
            path: model.path
            title: model.title
            artist: model.artist
            album: model.album
            durationText: model.durationText
            cover: model.cover
            liked: model.liked
            unplayable: model.unplayable === true
            explicit: model.explicit === true
            current: page.player && page.player.currentPath === model.path
            // Chosen from search results: play it and songs like it, not the whole list of results.
            onActivated: page.query.length > 0 ? page.library.playSimilar(model.path) : page.library.playModelRow(songList.model, index)
        }
    }

    // ---- Series: shows, seasons and episodes from your video folders ----
    SeriesPanel {
        objectName: "seriesPanel"
        anchors.fill: parent
        visible: !page.detailOpen && page.filter === "series"
        series: page.series
        video: page.video
        query: page.query
    }

    sidePanels: [
        SidePanel {
            width: Theme.sidePanelWidth
            height: 304
            title: qsTr("Recently Added")
            actionText: qsTr("See all")
            onActionClicked: page.filter = "songs"

            ListView {
                id: addedList
                anchors.fill: parent
                interactive: false
                clip: true
                spacing: 2
                model: page.library ? page.library.recentlyAdded : null
                delegate: CompactTrackRow {
                    required property int index
                    required property var model
                    width: addedList.width
                    visible: index < 5
                    height: index < 5 ? 48 : 0
                    cover: model.cover
                    title: model.title
                    subtitle: model.artist
                    trailing: model.durationText
                    onClicked: page.library.playModelRow(addedList.model, index)
                }
            }
            EmptyState {
                visible: addedList.count === 0
                anchors.centerIn: parent
                icon: "note"
                title: qsTr("Nothing yet")
            }
        },
        SidePanel {
            width: Theme.sidePanelWidth
            height: 170
            title: qsTr("Your Artists")
            actionText: qsTr("See all")
            onActionClicked: page.filter = "artists"

            ListView {
                id: artistRow
                anchors.fill: parent
                interactive: false
                clip: true
                orientation: ListView.Horizontal
                model: page.library ? page.library.artists : null
                delegate: ArtistBubble {
                    required property var model
                    width: Math.floor(artistRow.width / 3)
                    diameter: 56
                    cover: model.cover
                    name: model.name
                    subtitle: model.subtitle
                    visible: x < artistRow.width - 1
                    onClicked: page.library.openArtist(model.name)
                }
            }
            EmptyState {
                visible: artistRow.count === 0
                anchors.centerIn: parent
                icon: "person"
                title: qsTr("Nothing yet")
            }
        },
        Panel {
            width: Theme.sidePanelWidth
            height: 92
            fill: Theme.sidePanelBg

            Row {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12
                Icon { name: "bars"; size: 22; color: Theme.accent; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    width: parent.width - 22 - 12 - 22 - 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3
                    Text {
                        width: parent.width
                        text: page.library && page.library.scanning ? qsTr("Scanning your music...") : qsTr("Add more music")
                        color: Theme.textPrimary
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        font.weight: Font.Medium
                    }
                    Text {
                        width: parent.width
                        text: page.library ? (page.library.scanning ? page.library.scanStatus
                                              : qsTr("%n song(s) in your library", "", page.library.trackCount)) : ""
                        elide: Text.ElideRight
                        color: Theme.textTertiary
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                    }
                }
                Icon { name: "chevronRight"; size: 20; color: Theme.textSecondary; anchors.verticalCenter: parent.verticalCenter }
            }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: App.addMusicFolder() }
        }
    ]
}
