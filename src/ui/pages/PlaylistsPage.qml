import QtQuick
import QtQuick.Window
import Lyric.UI

// Your playlists (and Liked Songs) as cards; opening one shows its songs.
PageFrame {
    id: page

    property var library
    property var player
    // What the search box holds; it narrows the playlists, or the songs of the open playlist.
    property string query: ""
    hasSide: false

    readonly property bool detailOpen: library ? (library.detailKind === "playlist" || library.detailKind === "liked") : false

    title: detailOpen ? "" : qsTr("Playlists")
    readonly property string searchHint: detailOpen ? qsTr("Search in %1").arg(library ? library.detailTitle : "") : qsTr("Search playlists")

    Binding { target: page.library ? page.library.playlistGrid : null; property: "filterText"; value: page.query; when: page.visible && !page.detailOpen; restoreMode: Binding.RestoreNone }

    DetailView {
        anchors.fill: parent
        visible: page.detailOpen
        library: page.library
        player: page.player
        query: page.query
        onBackRequested: page.library.closeDetail()
    }

    GridView {
        id: grid
        anchors.fill: parent
        visible: !page.detailOpen
        clip: true
        cellWidth: 138
        cellHeight: 196
        boundsBehavior: Flickable.StopAtBounds
        model: page.library ? page.library.playlistGrid : null

        delegate: Item {
            required property var model
            width: grid.cellWidth
            height: grid.cellHeight
            MediaCard {
                width: 122
                cover: parent.model.cover
                icon: parent.model.icon
                title: parent.model.title
                subtitle: parent.model.subtitle
                onClicked: page.library.openPlaylist(parent.model.id)
                onPlayClicked: parent.model.id === -1 ? page.library.playLiked(false) : page.library.playPlaylist(parent.model.id, false)
            }
        }

        footer: Item {
            width: grid.width
            height: 60
            PillButton {
                y: 14
                text: qsTr("New playlist")
                icon: "plus"
                onClicked: App.newPlaylist()
            }
        }
    }
}
