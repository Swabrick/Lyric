import QtQuick
import Lyric.UI

// The video screen. It is a WATCH page, not a takeover: the video sits in the content area with its title and
// actions beneath it and the "Up next" list beside it (the video counterpart of Now Playing), the sidebar and top
// bar stay where they are. Layouts:
//   watch       video and Up next side by side (the default)
//   theater     the video across the whole width, Up next below it
//   fullscreen  the video alone, the whole window (only when you ask for it)
//   mini        a small player docked in the corner while you browse (see Main.qml: it sizes this item)
// The native video surface and the controls window lie over the same rectangle in every layout.
Item {
    id: root

    property var video
    property var mainWindow
    property bool fullscreen: false          // the window is in fullscreen
    property bool shown: false
    property string layout: "watch"          // watch | theater | mini
    readonly property string mode: fullscreen && layout !== "mini" ? "fullscreen" : layout
    signal backRequested()                   // leave the page: the video carries on in the mini player
    signal closeRequested()                  // stop and close the video
    signal expandRequested()                 // from the mini player back to the watch page
    signal fullscreenToggled()
    signal layoutRequested(string layout)

    readonly property real margin: 20
    readonly property bool wide: mode === "watch" || mode === "theater"
    readonly property real queueWidth: mode === "watch" ? Math.max(300, Math.min(400, width * 0.30)) : 0
    readonly property real metaHeight: 118
    // The picture: 16:9, as wide as the room allows, but never so tall that the title and actions are pushed away.
    readonly property real roomWidth: width - 2 * margin - (queueWidth > 0 ? queueWidth + margin : 0)
    readonly property real roomHeight: height - 2 * margin - metaHeight
    readonly property real stageWidth: mode === "fullscreen" ? width
                                      : mode === "mini" ? width
                                      : Math.max(160, Math.min(roomWidth, roomHeight * 16 / 9))
    readonly property real stageHeight: mode === "fullscreen" ? height : stageWidth * 9 / 16

    Rectangle {
        anchors.fill: parent
        radius: root.wide ? Theme.panelRadius : 0
        color: root.mode === "fullscreen" || root.mode === "mini" ? "black" : Theme.panelBg
        border.width: root.wide ? 1 : 0
        border.color: Theme.panelBorder
    }

    VideoSurface {
        id: surface
        x: root.mode === "fullscreen" || root.mode === "mini" ? 0 : root.margin
        y: root.mode === "fullscreen" || root.mode === "mini" ? 0 : root.margin
        width: root.stageWidth
        height: root.stageHeight
        controller: root.video
    }

    VideoOverlay {
        id: overlay
        surface: surface
        video: root.video
        mainWindow: root.mainWindow
        fullscreen: root.fullscreen
        shown: root.shown && root.video !== null && root.mode !== "mini"
        onBackRequested: root.backRequested()
        onFullscreenToggled: root.fullscreenToggled()
    }

    // ---- under the picture (watch, theater) ----
    Item {
        id: meta
        visible: root.wide
        x: root.margin
        y: root.margin + root.stageHeight + 14
        width: root.stageWidth
        height: root.metaHeight - 14

        Text {
            id: titleText
            width: parent.width
            text: root.video ? root.video.title : ""
            elide: Text.ElideRight
            maximumLineCount: 2
            wrapMode: Text.Wrap
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 20
            font.weight: Font.Medium
        }
        Text {
            y: titleText.height + 4
            width: parent.width
            text: root.video ? root.video.subtitle : ""
            elide: Text.ElideRight
            color: Theme.textSecondary
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
        }
        Row {
            anchors.bottom: parent.bottom
            spacing: 8
            PillButton { text: root.mode === "theater" ? qsTr("Normal view") : qsTr("Theater"); onClicked: root.layoutRequested(root.mode === "theater" ? "watch" : "theater") }
            PillButton { text: qsTr("Fullscreen"); onClicked: root.fullscreenToggled() }
            PillButton { text: qsTr("Mini player"); onClicked: root.backRequested() }
            PillButton { text: qsTr("Close"); onClicked: root.closeRequested() }
        }
    }

    // ---- Up next: beside the picture (watch) or below it (theater) ----
    VideoQueuePanel {
        id: queuePanel
        video: root.video
        visible: root.mode === "watch" || (root.mode === "theater" && height > 150)
        x: root.mode === "watch" ? root.margin + root.stageWidth + root.margin : root.margin
        y: root.mode === "watch" ? root.margin : root.margin + root.stageHeight + root.metaHeight + 6
        width: root.mode === "watch" ? root.queueWidth : root.stageWidth
        height: root.mode === "watch" ? root.height - 2 * root.margin : Math.max(0, root.height - y - root.margin)
    }

    // ---- the mini player's own controls (below its picture) ----
    Item {
        id: miniBar
        visible: root.mode === "mini"
        x: 0
        y: root.stageHeight
        width: root.width
        height: root.height - root.stageHeight

        Rectangle { anchors.fill: parent; color: Theme.sidePanelBg }
        Column {
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.right: miniButtons.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Text { width: parent.width; text: root.video ? root.video.title : ""; elide: Text.ElideRight; color: Theme.textPrimary; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.Medium }
            Text { width: parent.width; text: root.video ? root.video.subtitle : ""; elide: Text.ElideRight; color: Theme.textTertiary; font.family: Theme.fontFamily; font.pixelSize: 11 }
        }
        Row {
            id: miniButtons
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Repeater {
                model: [
                    { icon: root.video && root.video.playing ? "pause" : "play", act: "toggle" },
                    { icon: "fullscreen", act: "expand" },
                    { icon: "close", act: "close" }
                ]
                delegate: Rectangle {
                    required property var modelData
                    width: 30; height: 30; radius: 15
                    color: miniHover.hovered ? Theme.pillHover : "transparent"
                    Icon { anchors.centerIn: parent; name: modelData.icon; size: 16; color: Theme.textPrimary }
                    HoverHandler { id: miniHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler {
                        onTapped: modelData.act === "toggle" ? root.video.togglePause() : modelData.act === "expand" ? root.expandRequested() : root.closeRequested()
                    }
                }
            }
        }
        // Clicking the picture's area is handled by the native surface; the strip's blank part opens the watch page.
        TapHandler { onTapped: root.expandRequested() }
    }
}
