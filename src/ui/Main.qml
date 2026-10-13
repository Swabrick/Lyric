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
    property var playlists: null
    property string profileName: ""
    property url profilePicture: ""

    readonly property bool onNowPlaying: page === "nowplaying"

    function navigate(target) {
        if (target === page)
            return
        if (target === "nowplaying")
            pageBeforeNowPlaying = page
        page = target
    }

    function closeNowPlaying() {
        if (onNowPlaying)
            page = pageBeforeNowPlaying
    }

    // TEMPORARY development shortcut until the mini player exists:
    // F2 opens / closes the Now Playing screen. Escape also closes it.
    Shortcut { sequence: "F2"; onActivated: window.onNowPlaying ? window.closeNowPlaying() : window.navigate("nowplaying") }
    Shortcut { sequence: "Escape"; enabled: window.onNowPlaying; onActivated: window.closeNowPlaying() }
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
        playlists: window.playlists
        onNavigate: (target) => window.navigate(target)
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
        onSearchTextChanged: {
            if (searchText.length > 0 && window.page !== "search" && !window.onNowPlaying)
                window.navigate("search")
        }
    }

    Item {
        id: pageArea
        x: Theme.sidebarWidth
        y: Theme.topBarHeight
        width: parent.width - Theme.sidebarWidth - Theme.windowMarginRight
        height: parent.height - Theme.topBarHeight - Theme.windowMarginBottom

        // Each page fades in/out; hidden pages are not drawn and take no input.
        component PageSlot: Item {
            property string name
            anchors.fill: parent
            opacity: window.page === name ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.pageFadeMs } }
        }

        PageSlot { name: "home"; HomePage { anchors.fill: parent; player: window.player } }
        PageSlot { name: "search"; SearchPage { anchors.fill: parent; query: topBar.searchText } }
        PageSlot { name: "library"; LibraryPage { objectName: "libraryPage"; anchors.fill: parent } }
        PageSlot { name: "playlists"; PlaylistsPage { anchors.fill: parent } }
        PageSlot { name: "settings"; SettingsPage { anchors.fill: parent } }
        PageSlot { name: "nowplaying"; NowPlayingPage { anchors.fill: parent } }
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
