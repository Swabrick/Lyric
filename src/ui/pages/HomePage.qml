import QtQuick
import Lyric.UI

// Home: your own media, arranged by where it is stored. Every folder you added is a section:
// music folders show their sub-folders, video folders show their series and their movies.
// The chips narrow it to music, movies or series. On the right: the playing song's tempo,
// key and energy, and the queue.
PageFrame {
    id: page

    property var player
    property var library
    property var series
    // What the search box holds; it narrows the folders and files shown.
    property string query: ""
    property string filter: "all"   // all | music | movies | series

    readonly property bool detailOpen: library ? library.detailKind === "folder" : false
    readonly property string searchHint: detailOpen ? qsTr("Search in %1").arg(library ? library.detailTitle : "")
                                                    : qsTr("Search your folders and files")

    // Every location (music folders, then video folders) with the items that pass the chip and the search.
    readonly property var sections: {
        const locations = (library ? library.musicLocations : []).concat(series ? series.videoLocations : [])
        const needle = query.trim().toLowerCase()
        const result = []
        for (const location of locations) {
            const items = (location.items || []).filter(item => {
                if (filter === "music" && item.kind !== "folder") return false
                if (filter === "movies" && item.kind !== "movie") return false
                if (filter === "series" && item.kind !== "show") return false
                return needle.length === 0 || String(item.title).toLowerCase().indexOf(needle) >= 0
            })
            if (items.length > 0)
                result.push({ path: location.path, name: location.name, kind: location.kind, items: items })
        }
        return result
    }
    readonly property bool hasAnyFolder: (library ? library.musicLocations.length : 0) + (series ? series.videoLocations.length : 0) > 0

    title: detailOpen ? "" : qsTr("Home")

    header: Row {
        spacing: 12
        height: page.detailOpen ? 0 : implicitHeight
        visible: !page.detailOpen
        Chip { text: qsTr("All"); selected: page.filter === "all"; onClicked: page.filter = "all" }
        Chip { text: qsTr("Music"); selected: page.filter === "music"; onClicked: page.filter = "music" }
        Chip { text: qsTr("Movies"); selected: page.filter === "movies"; onClicked: page.filter = "movies" }
        Chip { text: qsTr("Series"); selected: page.filter === "series"; onClicked: page.filter = "series" }
    }

    // ---- An opened music folder ----
    DetailView {
        anchors.fill: parent
        visible: page.detailOpen
        library: page.library
        player: page.player
        query: page.query
        onBackRequested: page.library.closeDetail()
    }

    // ---- Nothing added yet ----
    Column {
        anchors.centerIn: parent
        visible: !page.detailOpen && !page.hasAnyFolder
        spacing: 20
        EmptyState {
            anchors.horizontalCenter: parent.horizontalCenter
            icon: "folder"
            title: qsTr("No folders yet")
            message: qsTr("Add the folders where your music and videos are. Lyric lists what it finds here, folder by folder.")
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 12
            PillButton { text: qsTr("Add music folder"); icon: "folder"; primary: true; onClicked: App.addMusicFolder() }
            PillButton { text: qsTr("Add video folder"); icon: "screen"; onClicked: App.addSeriesFolder() }
        }
    }

    // ---- Folders have been added, but nothing matches ----
    EmptyState {
        anchors.centerIn: parent
        visible: !page.detailOpen && page.hasAnyFolder && page.sections.length === 0
        icon: "search"
        title: page.query.length > 0 ? qsTr("No matches") : qsTr("Nothing of this kind yet")
        message: page.query.length > 0 ? qsTr("Nothing in your folders matches \u201c%1\u201d.").arg(page.query) : ""
    }

    // ---- The folders ----
    Flickable {
        anchors.fill: parent
        visible: !page.detailOpen && page.sections.length > 0
        contentHeight: folders.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: folders
            width: parent.width
            topPadding: 4
            spacing: 22

            Repeater {
                model: page.sections

                delegate: Column {
                    id: section
                    required property var modelData
                    width: folders.width
                    spacing: 10

                    // Folder name, where it is, how many items.
                    Item {
                        width: parent.width
                        height: 40

                        Icon {
                            id: kindIcon
                            y: 2
                            name: section.modelData.kind === "music" ? "note" : "screen"
                            size: 18
                            color: Theme.accent
                        }
                        Text {
                            id: folderName
                            x: 28
                            text: section.modelData.name
                            color: Theme.textPrimary
                            font.family: Theme.fontFamily
                            font.pixelSize: 16
                            font.weight: Font.Medium
                        }
                        Text {
                            anchors.right: parent.right
                            text: qsTr("%n item(s)", "", section.modelData.items.length)
                            color: Theme.textTertiary
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                        }
                        Text {
                            x: 28
                            y: folderName.height + 2
                            width: parent.width - 28 - 90
                            text: section.modelData.path
                            elide: Text.ElideMiddle
                            color: Theme.textTertiary
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                        }
                    }

                    ListView {
                        id: row
                        width: parent.width
                        height: 182
                        orientation: ListView.Horizontal
                        spacing: 16
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: section.modelData.items

                        delegate: MediaCard {
                            required property var modelData
                            width: 122
                            title: modelData.title
                            subtitle: modelData.subtitle
                            cover: modelData.cover !== undefined ? modelData.cover : ""
                            icon: modelData.kind === "folder" ? "folder" : (modelData.kind === "show" ? "screen" : "play")
                            onClicked: page.openItem(modelData)
                            onPlayClicked: page.playItem(modelData)
                        }
                    }
                }
            }
        }
    }

    // A card was opened: a music folder opens its songs; a series continues, a movie plays.
    function openItem(item) {
        if (item.kind === "folder")
            library.openFolder(item.path, item.recursive)
        else
            playItem(item)
    }

    function playItem(item) {
        if (item.kind === "folder")
            library.playFolder(item.path, item.recursive, false)
        else if (item.kind === "show")
            series.playShow(item.name)
        else if (item.kind === "movie")
            series.playEpisode(item.path)
    }

    sidePanels: [
        InfoPanel {
            id: info
            width: Theme.sidePanelWidth
            height: 150
            player: page.player
        },
        QueuePanel {
            width: Theme.sidePanelWidth
            height: page.height - info.height - 12
            player: page.player
        }
    ]
}
