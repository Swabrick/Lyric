import QtQuick
import Lyric.UI

// The video screen: a black stage with the native video surface, and the
// controls window laid over it. The page fills the whole window (mockup 1),
// so Main.qml hides the sidebar and top bar while it is shown.
Item {
    id: root

    property var video
    property var mainWindow
    property bool fullscreen: false
    property bool shown: false
    signal backRequested()
    signal fullscreenToggled()

    Rectangle { anchors.fill: parent; color: "black" }

    VideoSurface {
        id: surface
        anchors.fill: parent
        controller: root.video
    }

    VideoOverlay {
        id: overlay
        surface: surface
        video: root.video
        mainWindow: root.mainWindow
        fullscreen: root.fullscreen
        shown: root.shown && root.video !== null
        onBackRequested: root.backRequested()
        onFullscreenToggled: root.fullscreenToggled()
    }
}
