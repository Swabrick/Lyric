import QtQuick
import Lyric.UI

// Discover: shelves made for you (your top mixes, recents, recommendations, genres, new releases, something
// new ...) planned from what you listen to, plus what is popular. The search box at the top searches online
// music; choosing a song there plays it and songs like it. Your own files are on Home; this screen is online.
PageFrame {
    id: page
    hasSide: false

    property var library
    property var player
    property var youtube
    property var video
    // What the search box holds; here it searches online music.
    property var pulse: null       // PulseController (C++)
    property string query: ""     // the committed search (see TopBar.committedText); empty: show the feed
    readonly property string searchHint: mode === "music" ? qsTr("Search songs, artists, albums...") : qsTr("Search videos...")

    property string mode: "forYou"   // forYou | music
    signal searchRequested(string text)   // e.g. an artist was chosen: put its name in the search box
    property bool askedOnce: false
    property string toast: ""

    readonly property bool searchActive: query.trim().length > 0
    readonly property bool collectionOpen: youtube ? youtube.collectionOpen : false
    readonly property bool feedEmpty: mode === "music" ? shelves.length === 0 : forYouView.videoCount === 0
    readonly property var shelves: !youtube ? [] : (mode === "music" ? youtube.musicShelves : youtube.forYou)

    title: collectionOpen ? "" : qsTr("Discover")

    // ---- Search the box feeds ----
    // `query` is only the search that was asked for with Enter (or a suggestion); what is merely typed is searched by the
    // window and shown in the search box's drop-down, and this page stays as it is.
    onVisibleChanged: {
        if (youtube && !visible) youtube.search("")
    }
    // Initial feed load has one owner. Previously both visibility and completion paths
    // could trigger a refresh during startup, causing the page to rebuild repeatedly.
    Component.onCompleted: if (youtube && visible && !askedOnce) { askedOnce = true; youtube.refresh() }

    Binding { target: page.library ? page.library.suggestions : null; property: "filterText"; value: ""; when: page.visible; restoreMode: Binding.RestoreNone }

    // What the search finds depends on the tab: "Music" searches songs and plays them as audio only; "For you"
    // searches videos.
    Binding { target: page.youtube ? page.youtube : null; property: "searchMode"; value: page.mode === "music" ? "music" : "video" }

    Connections {
        target: page.youtube
        function onMessage(text) { page.toast = text; toastTimer.restart() }
    }
    Timer { id: toastTimer; interval: 4500; onTriggered: page.toast = "" }

    // ---- The "..." menu of a card or row ----
    function menuFor(item, x, y) {
        const items = []
        if (item.kind === "video" && item.videoId && page.video && page.mode !== "music") {
            // A video: it goes to the video player's own Up next list, not the music queue.
            items.push({ text: qsTr("Play"), icon: "play", run: () => page.video.playItem(item) })
            items.push({ text: qsTr("Play next"), icon: "next", run: () => page.video.queueItemNext(item) })
            items.push({ text: qsTr("Add to queue"), icon: "queue", run: () => page.video.queueItem(item) })
        } else if (item.playable) {
            items.push({ text: qsTr("Play"), icon: "play", run: () => page.youtube.play(item) })
            items.push({ text: qsTr("Play next"), icon: "next", run: () => page.youtube.playNext(item) })
            items.push({ text: qsTr("Add to queue"), icon: "queue", run: () => page.youtube.addToQueue(item) })
            items.push({ text: qsTr("Download..."), icon: "download", run: () => page.askDownload([item], item.title) })
            if (page.pulse)
                items.push({ text: qsTr("Not interested in this artist"), icon: "close", run: () => { page.pulse.notInterested(item); page.youtube.hideArtist(item) } })
        } else {
            items.push({ text: qsTr("Open"), icon: "folder", run: () => page.youtube.openCollection(item) })
        }
        App.openMenu(x, y, items)
    }

    property var pendingDownload: []
    function askDownload(items, label) {
        pendingDownload = items
        downloadDialog.open(label)
    }

    function activate(item) {
        if (item.mixQuery) youtube.playMix(item)          // a mix card: make the mix and play it
        else if (item.kind === "video" && item.videoId && video && mode !== "music") video.playItem(item)   // opens the watch screen; keeps the title and picture for "continue watching"
        else if (item.playable) youtube.play(item)         // a song: it plays, and songs like it follow
        else youtube.openCollection(item)                  // an album, playlist or artist: open it
    }

    // Something was chosen from the search results (or the drop-down under the search box).
    function pick(item) {
        if (youtube) youtube.rememberSearch(item)
        activate(item)
    }

    // ---- The Music tab is built from the shelves: quick picks, artists, then a row for each shelf ----
    function artistOf(item) {
        const s = item.subtitle || ""
        const i = s.indexOf("\u2022")
        return (i >= 0 ? s.substring(0, i) : s).trim()
    }
    function playableOf(shelf) {
        const out = []
        for (let i = 0; i < shelf.items.length; ++i)
            if (shelf.items[i].playable) out.push(shelf.items[i])
        return out
    }
    function artistsFrom(shelves) {
        const byName = {}
        const order = []
        for (let s = 0; s < shelves.length; ++s) {
            const items = shelves[s].items
            for (let i = 0; i < items.length; ++i) {
                const it = items[i]
                if (!it.playable || it.kind === "video") continue
                const name = artistOf(it)
                if (name.length === 0 || name.length > 40 || name.indexOf(",") >= 0 || name.indexOf("&") >= 0) continue
                const key = name.toLowerCase()
                if (!byName[key]) { byName[key] = { name: name, thumb: it.thumb, count: 0 }; order.push(key) }
                byName[key].count += 1
            }
        }
        const list = order.map(k => byName[k])
        list.sort((a, b) => b.count - a.count)
        return list.slice(0, 16)
    }
    // [{ type: "quick" | "artists" | "shelf", title, kicker, items | artists, wide }]
    function musicRows(shelves) {
        const rows = []
        const rest = []
        let quick = null, trending = null
        for (let i = 0; i < shelves.length; ++i) {
            const playable = playableOf(shelves[i])
            if (!quick && playable.length >= 6) quick = { title: shelves[i].title, items: playable.slice(0, 12) }
            else if (!trending && playable.length >= 6 && shelves[i].source !== "youtube") trending = { title: shelves[i].title, items: playable.slice(0, 12) }
            else rest.push(shelves[i])
        }
        if (quick) rows.push({ type: "quick", title: qsTr("Quick picks"), kicker: quick.title, items: quick.items })
        if (trending) rows.push({ type: "quick", title: qsTr("Trending songs for you"), kicker: trending.title, items: trending.items })
        const artists = artistsFrom(shelves)
        if (artists.length >= 3) rows.push({ type: "artists", title: qsTr("Artists for you"), artists: artists })
        for (let i = 0; i < rest.length; ++i)
            if (rest[i].items.length > 0)
                rows.push({ type: "shelf", title: rest[i].title, items: rest[i].items, wide: rest[i].source === "youtube" })
        return rows
    }
    // The videos of the "For you" grid: every video card of the feed once, YouTube's own shelves first.
    function forYouVideos() {
        const seen = {}
        const out = []
        const sources = [youtube ? youtube.youtubeShelves : [], youtube ? youtube.forYou : []]
        for (let s = 0; s < sources.length; ++s) {
            for (let i = 0; i < sources[s].length; ++i) {
                const items = sources[s][i].items
                for (let j = 0; j < items.length; ++j) {
                    const it = items[j]
                    if (!it.playable || !it.videoId || seen[it.videoId]) continue
                    if (s === 1 && it.kind !== "video") continue      // the second pass only adds videos
                    seen[it.videoId] = true
                    out.push(it)
                }
            }
        }
        return out
    }

    // "Explore now": play something from the "Discover something new" shelf.
    function exploreNow() {
        const list = youtube ? youtube.forYou : []
        for (let i = 0; i < list.length; ++i) {
            if (list[i].id === "discover-new" && list[i].items.length > 0) {
                const items = list[i].items
                activate(items[Math.floor(Math.random() * items.length)])
                return
            }
        }
        for (let i = 0; i < list.length; ++i) {
            if (list[i].items.length > 0 && list[i].items[0].playable) { activate(list[i].items[0]); return }
        }
    }

    header: Item {
        visible: !page.collectionOpen
        width: page.width - 40
        height: page.collectionOpen ? 0 : 40
        Row {
            spacing: 10
            Chip { text: qsTr("Music"); selected: page.mode === "music"; onClicked: page.mode = "music" }
            Chip { text: qsTr("For you"); selected: page.mode === "forYou"; onClicked: page.mode = "forYou" }
        }
        PillButton {
            anchors.right: parent.right
            text: qsTr("Refresh")
            icon: "refresh"
            enabled: page.youtube && !page.youtube.loading
            onClicked: page.youtube.refresh()
        }
    }

    // ---- Messages: status, missing yt-dlp, last event ----
    Column {
        id: banners
        anchors.left: parent.left
        anchors.right: parent.right
        spacing: 8
        visible: !page.collectionOpen

        Rectangle {
            width: parent.width
            height: visible ? 46 : 0
            visible: page.youtube && !page.youtube.extractorFound
            radius: 14
            color: Theme.pill
            Text {
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 200
                text: qsTr("yt-dlp is needed to play and download online music.")
                elide: Text.ElideRight
                color: Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }
            PillButton {
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: page.youtube && page.youtube.toolBusy ? page.youtube.toolStatus : qsTr("Install yt-dlp")
                primary: true
                enabled: page.youtube && !page.youtube.toolBusy
                onClicked: page.youtube.installExtractor()
            }
        }
        Text {
            width: parent.width
            visible: page.youtube && page.youtube.status.length > 0
            text: page.youtube ? page.youtube.status : ""
            wrapMode: Text.WordWrap
            color: "#E8C090"
            font.family: Theme.fontFamily
            font.pixelSize: 12
        }
        Text {
            width: parent.width
            visible: page.toast.length > 0
            text: page.toast
            wrapMode: Text.WordWrap
            color: Theme.accent
            font.family: Theme.fontFamily
            font.pixelSize: 12
        }
    }

    // ---- Search results ----
    // Music: songs in a list (audio only). For you: videos in the same grid as the feed.
    Item {
        id: searchView
        anchors.fill: parent
        anchors.topMargin: banners.height + (banners.height > 0 ? 8 : 0)
        visible: page.searchActive && !page.collectionOpen

        Text {
            id: resultsTitle
            text: page.youtube && page.youtube.searching ? qsTr("Searching for \u201c%1\u201d...").arg(page.query) : qsTr("Results for \u201c%1\u201d").arg(page.query)
            color: Theme.textSecondary
            font.family: Theme.fontFamily
            font.pixelSize: 13
        }
        SkeletonRows {
            anchors.top: resultsTitle.bottom
            anchors.topMargin: 10
            width: parent.width
            visible: page.mode === "music" && page.youtube && page.youtube.searching && page.youtube.searchResults.length === 0
            rows: 7
            rowHeight: 64
            artSize: 48
        }
        FeedSkeleton {
            anchors.top: resultsTitle.bottom
            anchors.topMargin: 14
            width: parent.width
            mode: "video"
            visible: page.mode !== "music" && page.youtube && page.youtube.searching && page.youtube.searchResults.length === 0
        }
        ListView {
            anchors.top: resultsTitle.bottom
            anchors.topMargin: 10
            anchors.bottom: parent.bottom
            width: parent.width
            clip: true
            visible: page.mode === "music"
            boundsBehavior: Flickable.StopAtBounds
            model: page.mode === "music" && page.youtube ? page.youtube.searchResults : []
            delegate: YtRow {
                required property var modelData
                required property int index
                width: ListView.view.width
                thumb: modelData.thumb
                title: modelData.title
                subtitle: modelData.subtitle
                duration: modelData.duration
                playable: modelData.playable
                explicit: modelData.explicit === true
                onHinted: if (modelData.videoId) page.youtube.hint(modelData.videoId)
                // The chosen song plays and a playlist of songs like it is made; the other results are not queued.
                onActivated: page.pick(modelData)
                onMenuRequested: (x, y) => page.menuFor(modelData, x, y)
            }
        }
        Flickable {
            id: videoResults
            anchors.top: resultsTitle.bottom
            anchors.topMargin: 14
            anchors.bottom: parent.bottom
            width: parent.width
            visible: page.mode !== "music"
            contentHeight: resultsGrid.height + 24
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            VideoGrid {
                id: resultsGrid
                width: parent.width
                videos: page.mode !== "music" && page.youtube ? page.youtube.searchResults : []
                onActivated: (item) => page.pick(item)
                onHinted: (item) => { if (item.videoId) page.youtube.warmVideo(item.videoId) }   // a video: look its streams up now
                onMenuRequested: (item, x, y) => page.menuFor(item, x, y)
            }
        }
    }

    // ---- The feed ----
    Flickable {
        id: feed
        anchors.fill: parent
        anchors.topMargin: banners.height + (banners.height > 0 ? 8 : 0)
        visible: !page.searchActive && !page.collectionOpen
        contentHeight: (page.mode === "music" ? musicColumn.height : forYouView.height) + 24
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        onAtYEndChanged: if (atYEnd && page.youtube && page.youtube.canLoadMore && page.mode === "music") page.youtube.loadMore()

        // -- Music: rows, each with its own purpose --
        Column {
            id: musicColumn
            width: parent.width
            spacing: 30
            topPadding: 4
            visible: page.mode === "music"

            Repeater {
                model: page.mode === "music" ? page.musicRows(page.shelves) : []
                delegate: Item {
                    id: rowItem
                    required property var modelData
                    width: musicColumn.width
                    height: rowLoader.item ? rowLoader.item.height : 0

                    Loader {
                        id: rowLoader
                        width: parent.width
                        sourceComponent: rowItem.modelData.type === "quick" ? quickComponent
                                       : (rowItem.modelData.type === "artists" ? artistsComponent : shelfComponent)
                    }

                    // The three kinds of row of the Music tab (see musicRows()).
                    Component {
                        id: quickComponent
                        QuickPicksGrid {
                            title: rowItem.modelData.title
                            kicker: rowItem.modelData.kicker || ""
                            items: rowItem.modelData.items
                            onActivated: (item) => page.activate(item)
                            onHinted: (item) => { if (item.videoId) page.youtube.hint(item.videoId) }
                            onMenuRequested: (item, x, y) => page.menuFor(item, x, y)
                            onPlayAllClicked: page.youtube.playList(rowItem.modelData.items, 0)
                        }
                    }
                    Component {
                        id: artistsComponent
                        ArtistRow {
                            title: rowItem.modelData.title
                            artists: rowItem.modelData.artists
                            onArtistClicked: (name) => page.searchRequested(name)
                        }
                    }
                    Component {
                        id: shelfComponent
                        ShelfRow {
                            title: rowItem.modelData.title
                            items: rowItem.modelData.items
                            wide: rowItem.modelData.wide === true
                            onActivated: (item) => page.activate(item)
                            onHinted: (item) => { if (item.videoId) page.youtube.hint(item.videoId) }
                            onMenuRequested: (item, x, y) => page.menuFor(item, x, y)
                        }
                    }
                }
            }
        }

        // -- For you: a grid of videos --
        ForYouView {
            id: forYouView
            width: parent.width
            visible: page.mode !== "music"
            youtube: page.youtube
            video: page.video
            onActivated: (item) => page.activate(item)
            onHinted: (item) => { if (item.videoId) page.youtube.warmVideo(item.videoId) }   // a video: look its streams up now
            onMenuRequested: (item, x, y) => page.menuFor(item, x, y)
        }

        // While the feed is on its way: the same layout, as shimmering placeholders.
        FeedSkeleton {
            width: parent.width
            mode: page.mode === "music" ? "music" : "video"
            visible: page.feedEmpty && page.youtube && page.youtube.loading
        }

        Item {
            width: parent.width
            y: 40
            height: 220
            visible: page.feedEmpty && !(page.youtube && page.youtube.loading)
            EmptyState {
                anchors.centerIn: parent
                icon: "discover"
                title: qsTr("Nothing to show yet")
                message: qsTr("Check the internet connection, then press Refresh.")
            }
        }
    }

    // ---- An opened album, playlist or artist ----
    Item {
        id: collectionView
        anchors.fill: parent
        visible: page.collectionOpen

        Rectangle {
            id: backButton
            width: 40
            height: 40
            radius: 20
            color: backHover.hovered ? Theme.pillHover : Theme.pill
            Icon { anchors.centerIn: parent; name: "back"; size: 20; color: Theme.textPrimary }
            HoverHandler { id: backHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: page.youtube.closeCollection() }
        }
        Cover {
            id: collectionArt
            anchors.top: backButton.bottom
            anchors.topMargin: 16
            width: 120
            height: 120
            round: 16
            source: App.remote(page.youtube ? page.youtube.collectionThumb : "")
        }
        Column {
            anchors.left: collectionArt.right
            anchors.leftMargin: 20
            anchors.right: parent.right
            anchors.verticalCenter: collectionArt.verticalCenter
            spacing: 6
            Text {
                width: parent.width
                text: page.youtube ? page.youtube.collectionTitle : ""
                elide: Text.ElideRight
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 24
                font.weight: Font.Medium
            }
            Text {
                width: parent.width
                text: page.youtube ? page.youtube.collectionSubtitle : ""
                elide: Text.ElideRight
                color: Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: 13
            }
            Row {
                spacing: 10
                topPadding: 6
                PillButton {
                    text: qsTr("Play all")
                    icon: "play"
                    primary: true
                    enabled: page.youtube && page.youtube.collectionItems.length > 0
                    onClicked: page.youtube.playList(page.youtube.collectionItems, 0)
                }
                PillButton {
                    text: qsTr("Download all...")
                    icon: "download"
                    enabled: page.youtube && page.youtube.collectionItems.length > 0
                    onClicked: page.askDownload(page.youtube.collectionItems, page.youtube.collectionTitle)
                }
            }
        }
        ListView {
            anchors.top: collectionArt.bottom
            anchors.topMargin: 18
            anchors.bottom: parent.bottom
            width: parent.width
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: page.youtube ? page.youtube.collectionItems : []
            delegate: YtRow {
                required property var modelData
                required property int index
                width: ListView.view.width
                number: index + 1
                title: modelData.title
                subtitle: modelData.subtitle
                duration: modelData.duration
                playable: modelData.playable
                explicit: modelData.explicit === true
                onHinted: if (modelData.videoId) page.youtube.hint(modelData.videoId)
                onActivated: page.youtube.playList(page.youtube.collectionItems, index)
                onMenuRequested: (x, y) => page.menuFor(modelData, x, y)
            }
            footer: Text {
                visible: page.youtube && page.youtube.collectionLoading
                height: visible ? 40 : 0
                text: qsTr("Loading...")
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }
        }
    }

    // ---- Download chooser ----
    DownloadDialog {
        id: downloadDialog
        ffmpegFound: page.youtube ? page.youtube.ffmpegFound : true
        onAccepted: (options) => {
            if (page.pendingDownload.length === 1) page.youtube.download(page.pendingDownload[0], options)
            else page.youtube.downloadAll(page.pendingDownload, options)
        }
    }
}
