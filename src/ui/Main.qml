import QtQuick
import QtQuick.Window
import Lyric.UI

// The application window: sidebar on the left, top bar and the current page
// on the right. Pages are switched by name ("home", "search", "library",
// "playlists", "settings", "nowplaying").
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
    readonly property string profileName: settings ? settings.profileName : ""
    readonly property url profilePicture: settings ? settings.profilePicture : ""

    // The slim player bar shows on every screen that doesn't already have full controls.
    readonly property bool showMini: player !== null && player.hasTrack && page !== "home" && page !== "nowplaying"

    readonly property bool onNowPlaying: page === "nowplaying"

    function navigate(target) {
        if (target === page)
            return
        if (target === "nowplaying")
            pageBeforeNowPlaying = page
        page = target
    }

    // ---- Things any screen can ask the window to do ----
    property string pendingPlaylistPath: ""

    Component.onCompleted: App.host = window

    function openPlaylist(id) {
        if (!library) return
        library.openPlaylist(id)
        navigate("playlists")
    }

    function newPlaylist(pathToAdd) {
        pendingPlaylistPath = pathToAdd || ""
        namePrompt.ask(qsTr("New playlist"), "")
    }

    function addMusicFolder() {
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
    Shortcut { sequence: "Ctrl+F"; onActivated: { window.navigate("search"); topBar.focusSearch() } }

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

    TopBar {
        id: topBar
        objectName: "topBar"
        x: Theme.sidebarWidth
        y: 0
        width: parent.width - Theme.sidebarWidth - Theme.windowMarginRight
        mode: window.onNowPlaying ? "nowPlaying" : "search"
        searchMaxWidth: window.page === "home" ? 345 : 480
        profileName: window.profileName
        profilePicture: window.profilePicture
        onBackClicked: window.closeNowPlaying()
        onSettingsClicked: window.navigate("settings")
        onProfileClicked: window.editProfile()
        onSearchAccepted: if (window.library) window.library.commitSearch(searchText)
        onSearchTextChanged: {
            if (searchText.length > 0 && window.page !== "search" && !window.onNowPlaying)
                window.navigate("search")
            searchDebounce.restart()
        }
    }

    // Search as you type, a moment after the last key.
    Timer {
        id: searchDebounce
        interval: 120
        onTriggered: if (window.library) window.library.search(topBar.searchText)
    }

    Item {
        id: pageArea
        x: Theme.sidebarWidth
        y: Theme.topBarHeight
        width: parent.width - Theme.sidebarWidth - Theme.windowMarginRight
        height: parent.height - Theme.topBarHeight - Theme.windowMarginBottom - (window.showMini ? miniPlayer.height + Theme.gutter : 0)

        // Each page fades in/out; hidden pages are not drawn and take no input.
        component PageSlot: Item {
            property string name
            anchors.fill: parent
            opacity: window.page === name ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.pageFadeMs } }
        }

        PageSlot { name: "home"; HomePage { anchors.fill: parent; player: window.player; library: window.library } }
        PageSlot {
            name: "search"
            SearchPage {
                anchors.fill: parent
                library: window.library
                player: window.player
                query: topBar.searchText
                onSearchRequested: (text) => topBar.searchText = text
            }
        }
        PageSlot { name: "library"; LibraryPage { objectName: "libraryPage"; anchors.fill: parent; library: window.library; player: window.player } }
        PageSlot { name: "playlists"; PlaylistsPage { anchors.fill: parent; library: window.library; player: window.player } }
        PageSlot { name: "settings"; SettingsPage { anchors.fill: parent; library: window.library; player: window.player; settings: window.settings } }
        PageSlot { name: "nowplaying"; NowPlayingPage { anchors.fill: parent; player: window.player; library: window.library } }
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
        function onChosen(folder) { if (window.library) window.library.addFolder(folder) }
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
            if (drop.hasUrls && window.player) {
                window.player.playFiles(drop.urls)
                drop.accept()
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
