import QtQuick
import QtQuick.Window
import Lyric.UI

// The application window: sidebar on the left, top bar and the current page
// on the right. Pages are switched by name ("discover", "home", "library",
// "playlists", "settings", "nowplaying", "video"). The search box in the top bar
// narrows what the current page shows (each page reads `query`).
Window {
    id: window

    width: 1280
    height: 800
    minimumWidth: 1000
    minimumHeight: 640
    visible: true
    title: "Lyric"
    color: Theme.windowBg

    property string page: "home"
    property string pageBeforeNowPlaying: "library"

    // Data and identity that the application supplies.
    property var player: null          // PlayerController (C++)
    property var library: null         // LibraryController (C++)
    property var playlists: null
    property var settings: null         // SettingsController (C++)
    property var sound: null            // SoundController (C++): output device, listening level, bass studio, diagnostics
    property var video: null            // VideoController (C++)
    property var series: null           // SeriesController (C++)
    property var glass: null            // GlassController (C++)
    property var media: null            // OsMediaIntegration (C++)
    property var plugins: null          // PluginController (C++)
    property var youtube: null          // YouTubeController (C++): Discover's feed, streaming, downloads
    property var pulse: null            // PulseController (C++): what Lyric learns from listening, and the radio's choices
    property bool startOnline: false    // was there a network connection at start-up?

    // Translucent surfaces while a Mica / Acrylic window material is active.
    Binding { target: Theme; property: "glass"; value: window.glass ? window.glass.active : false }
    readonly property string profileName: settings ? settings.profileName : ""
    readonly property url profilePicture: settings ? settings.profilePicture : ""

    // The slim player bar shows on every screen that doesn't already have full controls.
    readonly property bool showMini: player !== null && player.hasTrack && page !== "nowplaying" && page !== "video" && !videoOpen

    readonly property bool onNowPlaying: page === "nowplaying"
    readonly property bool inVideoPage: page === "video"
    // A video is open. On the video page it is the watch screen (inside the window, next to the sidebar); on any other
    // page it carries on in a small player docked in the corner; only "Fullscreen" takes the whole window.
    readonly property bool videoOpen: video !== null && video.active
    readonly property bool videoMini: videoOpen && !inVideoPage
    readonly property bool videoFullscreen: inVideoPage && fullscreen
    property string videoLayout: "watch"     // watch | theater
    property string pageBeforeVideo: "library"
    readonly property bool fullscreen: visibility === Window.FullScreen

    // The grey hint in the search box says what the box will search on this screen.
    readonly property string searchHint: {
        switch (page) {
        case "discover": return discoverPage.searchHint
        case "home": return homePage.searchHint
        case "library": return libraryPage.searchHint
        case "playlists": return playlistsPage.searchHint
        default: return qsTr("Search")
        }
    }

    function toggleFullscreen() {
        visibility = fullscreen ? Window.Windowed : Window.FullScreen
    }

    // Leaves the watch screen but keeps the video playing, in the mini player.
    function minimizeVideo() {
        if (fullscreen)
            visibility = Window.Windowed
        if (inVideoPage)
            page = pageBeforeVideo
    }

    // Leaves the video screen: the video is saved ("continue watching") and closed.
    function closeVideo() {
        if (video)
            video.close()
        if (fullscreen)
            visibility = Window.Windowed
        if (inVideoPage)
            page = pageBeforeVideo
    }

    function navigate(target) {
        if (target === page)
            return
        if (target === "nowplaying")
            pageBeforeNowPlaying = page
        if (target === "video")
            pageBeforeVideo = onNowPlaying ? pageBeforeNowPlaying : page
        // The search box belongs to the screen it was typed on: a new screen starts unfiltered.
        topBar.closeSearch()
        if (library)
            library.clearFilters()
        page = target
    }

    // ---- Things any screen can ask the window to do ----
    property string pendingPlaylistPath: ""

    Component.onCompleted: {
        App.host = window
        // Offline: Home (your own files). Online: back to where you were.
        if (startOnline && settings && settings.lastPage.length > 0 && settings.lastPage !== "video")
            page = settings.lastPage
    }
    onPageChanged: if (settings && page !== "video") settings.lastPage = page   // (a video is not there after a restart)

    function openMenu(x, y, items) { contextMenu.openAt(x, y, items) }

    function openPlaylist(id) {
        if (!library) return
        library.openPlaylist(id)
        navigate("playlists")
    }

    function newPlaylist(pathToAdd) {
        pendingPlaylistPath = pathToAdd || ""
        namePrompt.ask(qsTr("New playlist"), "")
    }

    // Which list the folder dialog adds to.
    property string pickerTarget: "music"

    function addSeriesFolder() {
        pickerTarget = "series"
        pickerLoader.active = true
        if (pickerLoader.status === Loader.Ready)
            pickerLoader.item.open()
    }

    function addMusicFolder() {
        pickerTarget = "music"
        pickerLoader.active = true
        if (pickerLoader.status === Loader.Ready)
            pickerLoader.item.open()
    }

    // The song menu (right-click, "..." on a row, or the "..." on the player).
    function openTrackMenu(path, x, y) {
        if (!library || !path) return
        const items = [
            { text: qsTr("Play"), icon: "play", run: () => library.playPath(path) },
            { text: qsTr("Play next"), icon: "next", run: () => library.playNextPath(path) },
            { text: qsTr("Add to queue"), icon: "queue", run: () => library.enqueuePath(path) },
            { text: library.isLiked(path) ? qsTr("Remove from Liked Songs") : qsTr("Add to Liked Songs"),
              icon: "heart", run: () => library.toggleLike(path) },
            { text: qsTr("Add to playlist"), header: true }
        ]
        for (let i = 0; i < library.playlists.count; ++i) {
            const p = library.playlists.get(i)
            if (p.id > 0)
                items.push({ text: p.title, icon: "note", run: ((id) => () => library.addToPlaylist(id, path))(p.id) })
        }
        items.push({ text: qsTr("New playlist..."), icon: "plus", run: () => newPlaylist(path) })
        contextMenu.openAt(x, y, items)
    }

    function editProfile() { profileDialog.open() }

    function closeNowPlaying() {
        if (onNowPlaying)
            page = pageBeforeNowPlaying
    }

    // Escape leaves the Now Playing screen.
    Shortcut { sequence: "Escape"; enabled: window.onNowPlaying; onActivated: window.closeNowPlaying() }
    Shortcut { sequence: "Ctrl+O"; onActivated: window.addMusicFolder() }
    Shortcut { sequence: "Ctrl+F"; onActivated: topBar.focusSearch() }

    // Playback keys (when the search box isn't being typed in).
    Shortcut { sequence: "Space"; enabled: !topBar.searchFocused && window.player !== null; onActivated: window.player.togglePlay() }
    Shortcut { sequence: "Left"; enabled: !topBar.searchFocused && window.player !== null; onActivated: window.player.seek(Math.max(0, window.player.position - 5)) }
    Shortcut { sequence: "Right"; enabled: !topBar.searchFocused && window.player !== null; onActivated: window.player.seek(window.player.position + 5) }
    Shortcut { sequence: "Ctrl+Left"; enabled: window.player !== null; onActivated: window.player.previous() }
    Shortcut { sequence: "Ctrl+Right"; enabled: window.player !== null; onActivated: window.player.next() }
    Shortcut { sequence: "Up"; enabled: !topBar.searchFocused && window.player !== null; onActivated: window.player.volume = Math.min(1, window.player.volume + 0.05) }
    Shortcut { sequence: "Down"; enabled: !topBar.searchFocused && window.player !== null; onActivated: window.player.volume = Math.max(0, window.player.volume - 0.05) }

    Sidebar {
        id: sidebar
        visible: !window.videoFullscreen
        x: 0
        y: 0
        width: Theme.sidebarWidth
        height: parent.height
        currentPage: window.onNowPlaying ? window.pageBeforeNowPlaying : window.page
        showPlaylists: !window.onNowPlaying
        playlists: window.library ? window.library.playlists : window.playlists
        onNavigate: (target) => window.navigate(target)
        onPlaylistClicked: (index) => window.openPlaylist(window.library.playlists.get(index).id)
        onAddPlaylistClicked: window.newPlaylist("")
    }

    // While the search drop-down is open, a press anywhere outside it closes it (and empties the box). The press is
    // not swallowed: whatever was pressed still gets it.
    MouseArea {
        anchors.fill: parent
        z: 30
        enabled: topBar.dropdownOpen
        visible: enabled
        acceptedButtons: Qt.AllButtons
        onPressed: (mouse) => { topBar.closeSearch(); mouse.accepted = false }
    }

    // What is typed on Discover is searched live; the drop-down shows the answer.
    Connections {
        target: topBar
        function onSearchTextChanged() {
            if (window.page === "discover" && window.youtube)
                window.youtube.search(topBar.searchText)
        }
    }

    TopBar {
        id: topBar
        objectName: "topBar"
        visible: !window.videoFullscreen
        z: 40      // above the pages, so the search drop-down can hang over them
        x: Theme.sidebarWidth
        y: 0
        width: parent.width - Theme.sidebarWidth - Theme.windowMarginRight
        mode: window.onNowPlaying ? "nowPlaying" : "search"
        placeholder: window.searchHint
        searchMaxWidth: 520
        profileName: window.profileName
        profilePicture: window.profilePicture
        // The drop-down under the search box belongs to Discover's online search.
        dropdownEnabled: window.page === "discover" && window.youtube !== null
        dropdownSearching: window.youtube ? window.youtube.searching : false
        dropdownResults: window.youtube && window.page === "discover" ? window.youtube.searchResults : []
        dropdownRecents: window.youtube ? window.youtube.recentSearches : []
        onBackClicked: window.closeNowPlaying()
        onSettingsClicked: window.navigate("settings")
        onProfileClicked: { topBar.closeSearch(); window.editProfile() }
        onItemChosen: (item) => discoverPage.pick(item)
        onItemQueued: (item) => { if (window.youtube) window.youtube.addToQueue(item) }
        onRecentRemoved: (item) => {
            if (!window.youtube) return
            window.youtube.forgetSearch(item.videoId || item.browseId || item.playlistId || item.title)
        }
        onRecentsCleared: { if (window.youtube) window.youtube.clearRecentSearches() }
    }

    Item {
        id: pageArea
        // The video screen covers the whole window (no sidebar or top bar).
        x: window.videoFullscreen ? 0 : Theme.sidebarWidth
        y: window.videoFullscreen ? 0 : Theme.topBarHeight
        width: window.videoFullscreen ? parent.width : parent.width - Theme.sidebarWidth - Theme.windowMarginRight
        height: window.videoFullscreen ? parent.height : parent.height - Theme.topBarHeight - Theme.windowMarginBottom - (window.showMini ? miniPlayer.height + Theme.gutter : 0)

        // Each page fades in/out; hidden pages are not drawn and take no input.
        component PageSlot: Item {
            property string name
            anchors.fill: parent
            opacity: window.page === name ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.pageFadeMs } }
        }

        PageSlot { name: "discover"; DiscoverPage { id: discoverPage; objectName: "discoverPage"; anchors.fill: parent; library: window.library; player: window.player; youtube: window.youtube; pulse: window.pulse; video: window.video; query: topBar.committedText; onSearchRequested: (text) => { topBar.searchText = text; topBar.commit(text) } } }
        PageSlot { name: "home"; HomePage { id: homePage; objectName: "homePage"; anchors.fill: parent; player: window.player; library: window.library; series: window.series; query: topBar.searchText } }
        PageSlot { name: "library"; LibraryPage { id: libraryPage; objectName: "libraryPage"; anchors.fill: parent; library: window.library; player: window.player; series: window.series; video: window.video; query: topBar.searchText } }
        PageSlot { name: "downloads"; DownloadsPage { anchors.fill: parent; youtube: window.youtube } }
        PageSlot { name: "playlists"; PlaylistsPage { id: playlistsPage; anchors.fill: parent; library: window.library; player: window.player; query: topBar.searchText } }
        PageSlot { name: "settings"; SettingsPage { anchors.fill: parent; library: window.library; player: window.player; settings: window.settings; sound: window.sound; glass: window.glass; media: window.media; plugins: window.plugins; youtube: window.youtube; pulse: window.pulse } }
        PageSlot { name: "nowplaying"; NowPlayingPage { anchors.fill: parent; player: window.player; library: window.library; settings: window.settings; blur: window.glass ? window.glass.blurAvailable : false } }
    }

    // The video: one persistent stage (it owns the native video surface, so the picture never has to be re-attached):
    // the watch screen on the video page, a small docked player on the other pages, the whole window in fullscreen.
    VideoPage {
        id: videoStage
        visible: window.videoOpen
        z: 35
        video: window.video
        mainWindow: window
        fullscreen: window.videoFullscreen
        shown: window.videoOpen && window.visible
        layout: window.videoMini ? "mini" : window.videoLayout
        readonly property real miniWidth: 384
        x: window.videoMini ? parent.width - Theme.windowMarginRight - width - 14
                            : (window.videoFullscreen ? 0 : Theme.sidebarWidth)
        y: window.videoMini ? parent.height - Theme.windowMarginBottom - height - 14
                            : (window.videoFullscreen ? 0 : Theme.topBarHeight)
        width: window.videoMini ? miniWidth : (window.videoFullscreen ? parent.width : parent.width - Theme.sidebarWidth - Theme.windowMarginRight)
        height: window.videoMini ? miniWidth * 9 / 16 + 56
                                 : (window.videoFullscreen ? parent.height : parent.height - Theme.topBarHeight - Theme.windowMarginBottom)
        onBackRequested: window.minimizeVideo()
        onCloseRequested: window.closeVideo()
        onExpandRequested: window.navigate("video")
        onFullscreenToggled: window.toggleFullscreen()
        onLayoutRequested: (layout) => window.videoLayout = layout
    }

    MiniPlayer {
        id: miniPlayer
        visible: window.showMini
        x: Theme.sidebarWidth
        y: parent.height - Theme.windowMarginBottom - height
        width: parent.width - Theme.sidebarWidth - Theme.windowMarginRight
        player: window.player
        onOpenRequested: window.navigate("nowplaying")
    }

    // ---- Folder dialog, loaded on demand so a missing Qt module can't stop the app ----
    Loader {
        id: pickerLoader
        active: false
        source: "FolderPicker.qml"
        onLoaded: item.open()
        onStatusChanged: {
            if (status === Loader.Error)
                toast.show(qsTr("The folder dialog is not available. Start Lyric with:  lyric.exe --add \"D:\\Music\""))
        }
    }
    Connections {
        target: pickerLoader.item
        ignoreUnknownSignals: true
        function onChosen(folder) {
            if (window.pickerTarget === "series") {
                if (window.series) window.series.addFolder(folder)
            } else if (window.library) {
                window.library.addFolder(folder)
            }
        }
    }

    ContextMenu { id: contextMenu }
    ProfileDialog { id: profileDialog; settings: window.settings }
    NamePrompt {
        id: namePrompt
        onAccepted: (text) => {
            if (!window.library) return
            const id = window.library.createPlaylist(text)
            if (window.pendingPlaylistPath.length > 0) {
                window.library.addToPlaylist(id, window.pendingPlaylistPath)
                window.pendingPlaylistPath = ""
            } else {
                window.openPlaylist(id)
            }
        }
    }
    Toast { id: toast }
    Connections {
        target: window.player
        ignoreUnknownSignals: true
        function onMessage(text) { toast.show(text) }
    }

    // Video and music take turns; a started video opens the video screen.
    Connections {
        target: window.video
        ignoreUnknownSignals: true
        function onStarted(path) {
            if (window.player && window.player.playing)
                window.player.pause()
            // A video that began by itself (the queue, autoplay) carries on where it is; one you chose opens the watch screen.
            if (!window.video.lastStartAutomatic)
                window.navigate("video")
        }
        function onEnded() { window.closeVideo() }
        function onMessage(text) { toast.show(text) }
    }
    Connections {
        target: window.player
        ignoreUnknownSignals: true
        function onStateChanged() {
            if (window.player.playing && window.video && window.video.playing)
                window.video.pause()
        }
    }
    Connections {
        target: window.series
        ignoreUnknownSignals: true
        function onMessage(text) { toast.show(text) }
    }

    // After a quiet spell while music plays, fade to the spectrum canvas.
    InputIdleTracker {
        id: idleTracker
        playing: window.player ? window.player.playing : false
        timeoutSeconds: window.settings ? window.settings.idleSeconds : 20
    }
    IdleCanvas { player: window.player; shown: idleTracker.idle }
    Connections {
        target: window.library
        ignoreUnknownSignals: true
        function onMessage(text) { toast.show(text) }
    }

    // Drop songs or folders anywhere on the window to play them.
    DropArea {
        id: dropArea
        anchors.fill: parent
        onDropped: (drop) => {
            if (drop.hasUrls) {
                const videoPattern = /\.(mkv|mp4|m4v|avi|mov|webm|wmv|flv|ts|mpg|mpeg)$/i
                const first = drop.urls[0].toString()
                if (window.video && videoPattern.test(first)) {
                    window.video.openUrl(drop.urls[0])
                    drop.accept()
                } else if (window.player) {
                    window.player.playFiles(drop.urls)
                    drop.accept()
                }
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        anchors.margins: 6
        visible: dropArea.containsDrag
        color: Qt.rgba(1, 1, 1, 0.03)
        radius: Theme.panelRadius
        border.width: 2
        border.color: Theme.accent
        Text {
            anchors.centerIn: parent
            text: qsTr("Drop to play")
            color: Theme.accent
            font.family: Theme.fontFamily
            font.pixelSize: 20
            font.weight: Font.Medium
        }
    }
}
