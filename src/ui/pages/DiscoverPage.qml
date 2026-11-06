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
    property string query: ""
    readonly property string searchHint: qsTr("Search songs, artists, albums...")

    property string mode: "forYou"   // forYou | music
    property bool askedOnce: false
    property string toast: ""

    readonly property bool searchActive: query.trim().length > 0
    readonly property bool collectionOpen: youtube ? youtube.collectionOpen : false
    readonly property var shelves: !youtube ? [] : (mode === "music" ? youtube.musicShelves : youtube.forYou)

    title: collectionOpen ? "" : qsTr("Discover")

    // ---- Search the box feeds ----
    onQueryChanged: if (youtube && visible) youtube.search(query)
    onVisibleChanged: {
        if (!youtube) return
        if (visible) youtube.search(query)
        else youtube.search("")
    }
    // Initial feed load has one owner. Previously both visibility and completion paths
    // could trigger a refresh during startup, causing the page to rebuild repeatedly.
    Component.onCompleted: if (youtube && visible && !askedOnce) { askedOnce = true; youtube.refresh() }

    Binding { target: page.library ? page.library.suggestions : null; property: "filterText"; value: ""; when: page.visible; restoreMode: Binding.RestoreNone }

    Connections {
        target: page.youtube
        function onMessage(text) { page.toast = text; toastTimer.restart() }
    }
    Timer { id: toastTimer; interval: 4500; onTriggered: page.toast = "" }

    // ---- The "..." menu of a card or row ----
    function menuFor(item, x, y) {
        const items = []
        if (item.playable) {
            items.push({ text: qsTr("Play"), icon: "play", run: () => page.youtube.play(item) })
            items.push({ text: qsTr("Play next"), icon: "next", run: () => page.youtube.playNext(item) })
            items.push({ text: qsTr("Add to queue"), icon: "queue", run: () => page.youtube.addToQueue(item) })
            items.push({ text: qsTr("Download..."), icon: "download", run: () => page.askDownload([item], item.title) })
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
        else if (item.kind === "video" && item.videoId && video) video.openUrl("https://www.youtube.com/watch?v=" + item.videoId)
        else if (item.playable) youtube.play(item)         // a song: it plays, and songs like it follow
        else youtube.openCollection(item)                  // an album, playlist or artist: open it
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
        ListView {
            anchors.top: resultsTitle.bottom
            anchors.topMargin: 10
            anchors.bottom: parent.bottom
            width: parent.width
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: page.youtube ? page.youtube.searchResults : []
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
                onActivated: page.activate(modelData)
                onMenuRequested: (x, y) => page.menuFor(modelData, x, y)
            }
        }
    }

    // ---- The feed ----
    Flickable {
        id: feed
        anchors.fill: parent
        anchors.topMargin: banners.height + (banners.height > 0 ? 8 : 0)
        visible: !page.searchActive && !page.collectionOpen
        contentHeight: shelfColumn.height + 24
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        onAtYEndChanged: if (atYEnd && page.youtube && page.youtube.canLoadMore && page.mode === "music") page.youtube.loadMore()

        Column {
            id: shelfColumn
            width: parent.width
            spacing: 22
            topPadding: 4

            // Welcome banner
            Rectangle {
                width: parent.width
                height: 150
                radius: 20
                clip: true
                visible: page.mode === "forYou"
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: Qt.rgba(0.09, 0.11, 0.15, 1) }
                    GradientStop { position: 0.6; color: Qt.rgba(0.14, 0.12, 0.13, 1) }
                    GradientStop { position: 1.0; color: Qt.rgba(0.28, 0.18, 0.12, 1) }
                }
                border.width: 1
                border.color: Theme.panelBorder
                Column {
                    anchors.left: parent.left
                    anchors.leftMargin: 30
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Text { text: qsTr("WELCOME TO LYRIC"); color: Theme.textTertiary; font.family: Theme.fontFamily; font.pixelSize: 11; font.letterSpacing: 1.5 }
                    Text { text: qsTr("Music Without Boundaries"); color: Theme.textPrimary; font.family: Theme.fontFamily; font.pixelSize: 28; font.weight: Font.Medium }
                    Text { text: qsTr("Discover. Play. Feel."); color: Theme.textSecondary; font.family: Theme.fontFamily; font.pixelSize: 14 }
                    Item { width: 1; height: 4 }
                    PillButton { text: qsTr("Explore now"); icon: "play"; primary: true; onClicked: page.exploreNow() }
                }
            }

            Repeater {
                model: page.shelves
                delegate: Column {
                    id: shelf
                    required property var modelData
                    required property int index
                    width: shelfColumn.width
                    spacing: 10
                    readonly property bool wide: modelData.source === "youtube"
                    readonly property bool editorial: index % 3 === 0
                    readonly property bool longListen: modelData.id === "long-listens"

                    Text {
                        text: shelf.modelData.title
                        color: Theme.textPrimary
                        font.family: Theme.fontFamily
                        font.pixelSize: 16
                        font.weight: Font.Medium
                    }
                    // Online song shelves get an editorial lead item and compact quick picks,
                    // rather than presenting every recommendation as an identical tile.
                    Column {
                        width: parent.width
                        spacing: 14
                        visible: (shelf.wide || shelf.editorial) && shelf.modelData.items.length >= 3
                        Row {
                            width: parent.width
                            height: 218
                            spacing: 18
                            MediaCard {
                                id: featuredCard
                                width: Math.min(250, parent.width * 0.38)
                                artHeight: 164
                                round: 14
                                title: shelf.modelData.items[0].title
                                subtitle: shelf.modelData.items[0].subtitle
                                cover: App.remote(shelf.modelData.items[0].thumb)
                                onHinted: if (shelf.modelData.items[0].videoId) page.youtube.hint(shelf.modelData.items[0].videoId)
                                onClicked: page.activate(shelf.modelData.items[0])
                                onPlayClicked: page.activate(shelf.modelData.items[0])
                            }
                            Column {
                                width: parent.width - featuredCard.width - parent.spacing
                                spacing: 2
                                Text {
                                    text: qsTr("QUICK PICKS")
                                    color: Theme.textTertiary
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 10
                                    font.letterSpacing: 1.3
                                    font.weight: Font.DemiBold
                                }
                                Repeater {
                                    model: shelf.modelData.items.slice(1, 4)
                                    delegate: YtRow {
                                        required property var modelData
                                        width: parent.width
                                        height: 58
                                        thumb: modelData.thumb
                                        title: modelData.title
                                        subtitle: modelData.subtitle
                                        duration: modelData.duration
                                        playable: modelData.playable
                                        onHinted: if (modelData.videoId) page.youtube.hint(modelData.videoId)
                                        onActivated: page.activate(modelData)
                                        onMenuRequested: (x, y) => page.menuFor(modelData, x, y)
                                    }
                                }
                            }
                        }
                        ListView {
                            width: parent.width
                            height: 186
                            orientation: ListView.Horizontal
                            spacing: 16
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: shelf.modelData.items.slice(4)
                            delegate: MediaCard {
                                id: card
                                required property var modelData
                                width: 176
                                artHeight: 124
                                title: modelData.title
                                subtitle: modelData.subtitle
                                cover: App.remote(modelData.thumb)
                                onHinted: if (modelData.videoId) page.youtube.hint(modelData.videoId)
                                onClicked: page.activate(modelData)
                                onPlayClicked: page.activate(modelData)
                                TapHandler {
                                    acceptedButtons: Qt.RightButton
                                    onTapped: (point) => {
                                        const p = card.mapToItem(null, point.position.x, point.position.y)
                                        page.menuFor(card.modelData, p.x, p.y)
                                    }
                                }
                            }
                        }
                    }
                    ListView {
                        width: parent.width
                        height: shelf.longListen ? 232 : (shelf.wide ? 186 : 214)
                        visible: shelf.longListen || !shelf.wide || shelf.modelData.items.length < 3
                        orientation: ListView.Horizontal
                        spacing: 16
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: shelf.modelData.items
                        delegate: MediaCard {
                            id: card
                            required property var modelData
                            width: shelf.longListen ? 260 : (shelf.wide ? 220 : 150)
                            artHeight: shelf.longListen ? 164 : (shelf.wide ? 124 : 150)
                            title: modelData.title
                            subtitle: modelData.subtitle
                            cover: App.remote(modelData.thumb)
                            onHinted: if (modelData.videoId) page.youtube.hint(modelData.videoId)
                            onClicked: page.activate(modelData)
                            onPlayClicked: page.activate(modelData)
                            TapHandler {
                                acceptedButtons: Qt.RightButton
                                onTapped: (point) => {
                                    const p = card.mapToItem(null, point.position.x, point.position.y)
                                    page.menuFor(card.modelData, p.x, p.y)
                                }
                            }
                        }
                    }
                }
            }

            // Nothing yet.
            Item {
                width: parent.width
                height: 220
                visible: page.shelves.length === 0
                EmptyState {
                    anchors.centerIn: parent
                    icon: "discover"
                    title: page.youtube && page.youtube.loading ? qsTr("Loading...") : qsTr("Nothing to show yet")
                    message: page.youtube && page.youtube.loading ? "" : qsTr("Check the internet connection, then press Refresh.")
                }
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
