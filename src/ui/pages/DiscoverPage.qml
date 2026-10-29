import QtQuick
import Lyric.UI

// Discover: a YouTube-style home. Shelves of music (about 60 %) and of general YouTube (about
// 40 %), a search box (the one at the top searches YouTube here), albums and playlists you can
// open, streaming playback, and downloads. Your own files are on Home; this screen is online.
PageFrame {
    id: page

    property var library
    property var player
    property var youtube
    // What the search box holds; here it searches YouTube.
    property string query: ""
    readonly property string searchHint: qsTr("Search YouTube")

    property string mode: "forYou"   // forYou | music | youtube
    property bool askedOnce: false
    property string toast: ""

    readonly property bool searchActive: query.trim().length > 0
    readonly property bool collectionOpen: youtube ? youtube.collectionOpen : false
    readonly property var shelves: !youtube ? [] : (mode === "music" ? youtube.musicShelves : (mode === "youtube" ? youtube.youtubeShelves : youtube.forYou))

    title: collectionOpen ? "" : qsTr("Discover")

    // ---- Search the box feeds ----
    onQueryChanged: if (youtube && visible) youtube.search(query)
    onVisibleChanged: {
        if (!youtube) return
        if (visible) {
            youtube.search(query)
            if (!askedOnce) {
                askedOnce = true
                if (!youtube.loading) youtube.refresh()
            }
        } else {
            youtube.search("")
        }
    }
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
        if (item.playable) youtube.play(item)
        else youtube.openCollection(item)
    }

    header: Row {
        spacing: 10
        visible: !page.collectionOpen
        height: page.collectionOpen ? 0 : implicitHeight
        Chip { text: qsTr("For you"); selected: page.mode === "forYou"; onClicked: page.mode = "forYou" }
        Chip { text: qsTr("Music"); selected: page.mode === "music"; onClicked: page.mode = "music" }
        Chip { text: qsTr("YouTube"); selected: page.mode === "youtube"; onClicked: page.mode = "youtube" }
        Item { width: 18; height: 1 }
        PillButton { text: qsTr("Refresh"); icon: "refresh"; enabled: page.youtube && !page.youtube.loading; onClicked: page.youtube.refresh() }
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
                text: qsTr("yt-dlp is needed to play and download from YouTube.")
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
            text: page.youtube && page.youtube.searching ? qsTr("Searching YouTube for \u201c%1\u201d...").arg(page.query) : qsTr("Results for \u201c%1\u201d").arg(page.query)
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
                onActivated: page.youtube.playList(page.youtube.searchResults, index)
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
        onAtYEndChanged: if (atYEnd && page.youtube && page.youtube.canLoadMore && page.mode !== "youtube") page.youtube.loadMore()

        Column {
            id: shelfColumn
            width: parent.width
            spacing: 22
            topPadding: 4

            Repeater {
                model: page.shelves
                delegate: Column {
                    id: shelf
                    required property var modelData
                    width: shelfColumn.width
                    spacing: 10
                    readonly property bool wide: modelData.source === "youtube"

                    Text {
                        text: shelf.modelData.title
                        color: Theme.textPrimary
                        font.family: Theme.fontFamily
                        font.pixelSize: 16
                        font.weight: Font.Medium
                    }
                    ListView {
                        width: parent.width
                        height: shelf.wide ? 186 : 214
                        orientation: ListView.Horizontal
                        spacing: 16
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: shelf.modelData.items
                        delegate: MediaCard {
                            id: card
                            required property var modelData
                            width: shelf.wide ? 220 : 150
                            artHeight: shelf.wide ? 124 : 150
                            title: modelData.title
                            subtitle: modelData.subtitle
                            cover: App.remote(modelData.thumb)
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
                    title: page.youtube && page.youtube.loading ? qsTr("Loading YouTube...") : qsTr("Nothing to show yet")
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

    sidePanels: [
        SidePanel {
            id: downloadsPanel
            width: Theme.sidePanelWidth
            height: 270
            title: qsTr("Downloads")
            actionText: page.youtube && page.youtube.downloads.count > 0 ? qsTr("Clear") : qsTr("Open folder")
            onActionClicked: page.youtube && page.youtube.downloads.count > 0 ? page.youtube.clearFinishedDownloads() : page.youtube.openDownloadsFolder()

            ListView {
                id: downloadList
                anchors.fill: parent
                clip: true
                spacing: 4
                boundsBehavior: Flickable.StopAtBounds
                model: page.youtube ? page.youtube.downloads : null
                delegate: DownloadRow {
                    required property var model
                    width: downloadList.width
                    thumb: model.thumb
                    title: model.title
                    label: model.label
                    state: model.state
                    progress: model.progress
                    detail: model.detail
                    onCancelRequested: page.youtube.cancelDownload(model.id)
                    onRetryRequested: page.youtube.retryDownload(model.id)
                    onRemoveRequested: page.youtube.removeDownload(model.id)
                    onShowRequested: page.youtube.showInFolder(model.id)
                }
            }
            EmptyState {
                visible: downloadList.count === 0
                anchors.centerIn: parent
                icon: "download"
                title: qsTr("No downloads")
                message: qsTr("Use the ... menu on a song or video, then Download.")
            }
        },
        SidePanel {
            width: Theme.sidePanelWidth
            height: page.height - downloadsPanel.height - 12
            title: qsTr("Suggestions")

            ListView {
                id: suggestionList
                anchors.fill: parent
                interactive: false
                clip: true
                spacing: 2
                model: page.library ? page.library.suggestions : null
                delegate: CompactTrackRow {
                    required property int index
                    required property var model
                    width: suggestionList.width
                    visible: index < 4
                    height: index < 4 ? 48 : 0
                    cover: model.cover
                    title: model.title
                    subtitle: model.artist
                    trailing: model.durationText
                    onClicked: page.library.playModelRow(suggestionList.model, index)
                }
            }
            EmptyState {
                visible: suggestionList.count === 0
                anchors.centerIn: parent
                icon: "note"
                title: qsTr("Nothing yet")
                message: qsTr("Songs of yours you have not played yet will be suggested here.")
            }
        }
    ]
}
