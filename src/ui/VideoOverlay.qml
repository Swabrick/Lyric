import QtQuick
import QtQuick.Window
import Lyric.UI

// The video controls (mockup 1): a transparent, frameless window laid exactly
// over the video picture. It has to be a separate window because the video is
// drawn into a native window that Qt Quick cannot draw above.
//
// Mouse movement shows the controls, a few quiet seconds hide them again;
// a click pauses, a double-click toggles fullscreen.
Window {
    id: overlay

    property Item surface: null      // the VideoSurface whose rectangle we cover
    property var video: null         // VideoController
    property var mainWindow: null
    property bool shown: false
    property bool fullscreen: false
    signal backRequested()
    signal fullscreenToggled()

    flags: Qt.FramelessWindowHint | Qt.Tool
    color: "transparent"
    visible: shown && surface !== null && mainWindow !== null && mainWindow.visible
    transientParent: mainWindow

    function sync() {
        if (!surface)
            return
        const r = surface.screenRect()
        if (r.width > 0 && r.height > 0) {
            x = r.x
            y = r.y
            width = r.width
            height = r.height
        }
    }
    onVisibleChanged: if (visible) { sync(); root.forceActiveFocus() }
    onSurfaceChanged: sync()
    Connections {
        target: overlay.mainWindow
        ignoreUnknownSignals: true
        function onXChanged() { overlay.sync() }
        function onYChanged() { overlay.sync() }
        function onWidthChanged() { overlay.sync() }
        function onHeightChanged() { overlay.sync() }
    }
    Timer { interval: 150; repeat: true; running: overlay.visible; onTriggered: overlay.sync() }

    property string openMenu: ""     // "", "audio" or "subtitles"
    onOpenMenuChanged: if (video) video.setMenuOpen(openMenu !== "")

    readonly property bool controlsShown: video ? video.overlayVisible : true

    Item {
        id: root
        anchors.fill: parent
        focus: true

        // ---- Mouse: any movement wakes the controls ----
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton
            cursorShape: overlay.controlsShown ? Qt.ArrowCursor : Qt.BlankCursor
            onPositionChanged: if (overlay.video) overlay.video.userActivity()
            onClicked: { if (overlay.openMenu !== "") overlay.openMenu = ""; else if (overlay.video) overlay.video.togglePause() }
            onDoubleClicked: overlay.fullscreenToggled()
            onWheel: (w) => { if (overlay.video) { overlay.video.volume = Math.max(0, Math.min(1, overlay.video.volume + (w.angleDelta.y > 0 ? 0.05 : -0.05))); overlay.video.userActivity() } }
        }

        // ---- Keyboard ----
        Keys.onPressed: (e) => {
            if (!overlay.video) return
            overlay.video.userActivity()
            const shift = (e.modifiers & Qt.ShiftModifier) !== 0
            switch (e.key) {
            case Qt.Key_Space: overlay.video.togglePause(); break
            case Qt.Key_Left: overlay.video.seekBy(shift ? -30 : -5); break
            case Qt.Key_Right: overlay.video.seekBy(shift ? 30 : 5); break
            case Qt.Key_Up: overlay.video.volume = Math.min(1, overlay.video.volume + 0.05); break
            case Qt.Key_Down: overlay.video.volume = Math.max(0, overlay.video.volume - 0.05); break
            case Qt.Key_F: case Qt.Key_F11: overlay.fullscreenToggled(); break
            case Qt.Key_N: overlay.video.next(); break
            case Qt.Key_P: overlay.video.previous(); break
            case Qt.Key_A: overlay.openMenu = overlay.openMenu === "audio" ? "" : "audio"; break
            case Qt.Key_S: overlay.openMenu = overlay.openMenu === "subtitles" ? "" : "subtitles"; break
            case Qt.Key_BracketLeft: case Qt.Key_Z: overlay.video.adjustSubtitleDelay(-0.1); break
            case Qt.Key_BracketRight: case Qt.Key_X: overlay.video.adjustSubtitleDelay(0.1); break
            case Qt.Key_Escape:
                if (overlay.openMenu !== "") overlay.openMenu = ""
                else if (overlay.fullscreen) overlay.fullscreenToggled()
                else overlay.backRequested()
                break
            default: return
            }
            e.accepted = true
        }

        // ---- Top: logo, back, badges ----
        Rectangle {
            id: topFade
            width: parent.width
            height: 110
            opacity: overlay.controlsShown ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 220 } }
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.62) }
                GradientStop { position: 1; color: "transparent" }
            }
        }
        Row {
            id: topRow
            x: 28
            y: 20
            spacing: 22
            opacity: overlay.controlsShown ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 220 } }
            HoverHandler { onHoveredChanged: if (overlay.video) overlay.video.setPointerOnControls(hovered) }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "LYRIC"
                color: Theme.accentBright
                font.family: Theme.fontFamily
                font.pixelSize: 20
                font.letterSpacing: 5
                font.weight: Font.Light
            }
            Row {
                id: backButton
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Icon { anchors.verticalCenter: parent.verticalCenter; name: "arrowLeft"; size: 20; color: backHover.hovered ? Theme.accentBright : Theme.textPrimary }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Back to Library")
                    color: backHover.hovered ? Theme.accentBright : Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: 13
                }
                HoverHandler { id: backHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: overlay.backRequested() }
            }
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: 28
            y: 22
            spacing: 14
            opacity: overlay.controlsShown ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 220 } }
            Repeater {
                model: overlay.video ? overlay.video.badges : []
                delegate: Rectangle {
                    required property string modelData
                    height: 24
                    width: badgeText.implicitWidth + 16
                    radius: 5
                    color: "transparent"
                    border.width: 1
                    border.color: Qt.rgba(1, 1, 1, 0.65)
                    Text {
                        id: badgeText
                        anchors.centerIn: parent
                        text: modelData
                        color: Theme.textPrimary
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }
                }
            }
        }

        // ---- Bottom: title, progress, controls ----
        Rectangle {
            width: parent.width
            height: 230
            anchors.bottom: parent.bottom
            opacity: overlay.controlsShown ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 220 } }
            gradient: Gradient {
                GradientStop { position: 0; color: "transparent" }
                GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.82) }
            }
        }
        Item {
            id: bottom
            x: 28
            width: parent.width - 56
            height: 170
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 18
            opacity: overlay.controlsShown ? 1 : 0
            visible: opacity > 0.01
            Behavior on opacity { NumberAnimation { duration: 220 } }
            HoverHandler { onHoveredChanged: if (overlay.video) overlay.video.setPointerOnControls(hovered) }

            Column {
                id: titles
                spacing: 3
                Text {
                    text: overlay.video ? overlay.video.title : ""
                    width: bottom.width * 0.7
                    elide: Text.ElideRight
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: 22
                    font.weight: Font.Medium
                }
                Text {
                    text: overlay.video ? overlay.video.subtitle : ""
                    visible: text.length > 0
                    color: Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: 14
                }
            }

            SeekBar {
                id: seek
                y: 66
                width: parent.width
                value: overlay.video ? overlay.video.position : 0
                maximum: overlay.video ? overlay.video.duration : 0
                fillColor: Theme.accentBright
                onSeekRequested: (s) => overlay.video.seek(s)
            }
            Text {
                y: 86
                text: Format.time(seek.shown)
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }
            Text {
                y: 86
                x: parent.width - width
                text: overlay.video && overlay.video.duration > 0 ? Format.time(overlay.video.duration) : ""
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }

            // Transport, centred.
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 104
                spacing: 24
                TransportButton {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 38
                    icon: "shuffle"
                    active: overlay.video ? overlay.video.shuffle : false
                    onClicked: overlay.video.shuffle = !overlay.video.shuffle
                }
                TransportButton { anchors.verticalCenter: parent.verticalCenter; size: 38; icon: "previous"; filledIcon: true; onClicked: overlay.video.previous() }
                TransportButton {
                    anchors.verticalCenter: parent.verticalCenter
                    big: true
                    size: 58
                    iconSize: 26
                    icon: overlay.video && overlay.video.playing ? "pause" : "play"
                    filledIcon: true
                    onClicked: overlay.video.togglePause()
                }
                TransportButton { anchors.verticalCenter: parent.verticalCenter; size: 38; icon: "next"; filledIcon: true; enabled: overlay.video ? overlay.video.hasNext : false; onClicked: overlay.video.next() }
                TransportButton {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 38
                    icon: "repeat"
                    active: overlay.video ? overlay.video.repeat !== "off" : false
                    onClicked: overlay.video.repeat = overlay.video.repeat === "off" ? "all" : (overlay.video.repeat === "all" ? "one" : "off")
                }
            }

            // Left: audio / subtitles. Right: volume, fullscreen.
            Row {
                y: 116
                spacing: 8
                PillButton {
                    text: qsTr("Audio")
                    onClicked: overlay.openMenu = overlay.openMenu === "audio" ? "" : "audio"
                }
                PillButton {
                    text: qsTr("Subtitles")
                    onClicked: overlay.openMenu = overlay.openMenu === "subtitles" ? "" : "subtitles"
                }
            }
            Row {
                anchors.right: parent.right
                y: 112
                spacing: 14
                VolumeSlider {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 130
                    value: overlay.video ? overlay.video.volume : 1
                    onMoved: (v) => overlay.video.volume = v
                }
                TransportButton {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 34
                    icon: "screen"
                    onClicked: overlay.fullscreenToggled()
                }
            }
        }

        // ---- Track menus ----
        VideoMenu {
            visible: overlay.openMenu === "audio"
            x: 28
            y: bottom.y - height - 6
            title: qsTr("Audio")
            options: overlay.video ? overlay.video.audioTracks : []
            onPicked: (id) => { overlay.video.selectAudio(id) }
            onCloseRequested: overlay.openMenu = ""
        }
        VideoMenu {
            visible: overlay.openMenu === "subtitles"
            x: 28
            y: bottom.y - height - 6
            title: qsTr("Subtitles")
            options: overlay.video ? overlay.video.subtitleTracks : []
            showDelay: true
            delay: overlay.video ? overlay.video.subtitleDelay : 0
            onPicked: (id) => { overlay.video.selectSubtitle(id) }
            onDelayStep: (s) => overlay.video.adjustSubtitleDelay(s)
            onDelayReset: overlay.video.resetSubtitleDelay()
            onCloseRequested: overlay.openMenu = ""
        }

        // ---- Decoder readout, bottom-right, quiet ----
        Text {
            anchors.right: parent.right
            anchors.rightMargin: 28
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 6
            opacity: overlay.controlsShown ? 0.7 : 0
            text: overlay.video && overlay.video.hwdec.length > 0
                  ? (overlay.video.hwdec === "software" ? qsTr("Decoding: software") : qsTr("GPU decode: %1").arg(overlay.video.hwdec))
                  : ""
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 11
        }

        // ---- Errors ----
        Text {
            anchors.centerIn: parent
            visible: overlay.video && overlay.video.error.length > 0
            text: overlay.video ? overlay.video.error : ""
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 16
        }
    }
}
