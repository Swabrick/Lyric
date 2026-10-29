pragma Singleton
import QtQuick

// How screens ask the main window to do things (open a menu, pick a folder,
// navigate). The window registers itself here at start-up. Used instead of
// QML's attached `Window.window`, which is null inside non-item objects such
// as a TapHandler.
QtObject {
    property var host: null

    function openTrackMenu(path, x, y) { if (host) host.openTrackMenu(path, x, y) }
    function addMusicFolder() { if (host) host.addMusicFolder() }
    function newPlaylist(pathToAdd) { if (host) host.newPlaylist(pathToAdd || "") }
    function navigate(page) { if (host) host.navigate(page) }
    function openPlaylist(id) { if (host) host.openPlaylist(id) }
    function editProfile() { if (host) host.editProfile() }
    function addSeriesFolder() { if (host) host.addSeriesFolder() }
    function openMenu(x, y, items) { if (host) host.openMenu(x, y, items) }
    // A picture on the web, served (and cached on disk) by the image provider.
    function remote(url) { return url ? "image://cover/" + encodeURIComponent(url) : "" }
}
