import QtQuick
import QtQuick.Shapes
import QtQuick.Window
import Lyric.UI

// The big "now playing" card of the Home screen: artwork, title and artist,
// transport controls, progress, synced lyrics, volume - on a soft glow tinted
// with colours taken from the artwork.
//
// Dimensions are the mockup's at ~685 x 616; `u` scales everything up when the
// window is larger (capped, so a full-screen card doesn't look empty).
Item {
    id: root

    property var player
    property var library
    readonly property real u: Math.max(1, Math.min(width / 685, height / 616, 1.45))

    // ---- Colours: from the artwork if it has any, otherwise the warm default ----
    readonly property bool hasPalette: player ? player.hasPalette : false
    readonly property color glowA: hasPalette ? player.palette[0] : "#B9774A"
    readonly property color glowB: hasPalette ? player.palette[Math.min(1, player.palette.length - 1)] : "#8A5A3B"
    readonly property color accent: hasPalette && player.accent.valid ? player.accent : Theme.accent

    property color shownGlowA: glowA
    property color shownGlowB: glowB
    property color shownAccent: accent
    Behavior on shownGlowA { ColorAnimation { duration: 700 } }
    Behavior on shownGlowB { ColorAnimation { duration: 700 } }
    Behavior on shownAccent { ColorAnimation { duration: 500 } }

    // ---- Background glow ----
    Shape {
        anchors.fill: parent
        antialiasing: true

        ShapePath {
            strokeColor: "transparent"
            fillGradient: RadialGradient {
                centerX: root.width * 0.80
                centerY: root.height * 0.22
                centerRadius: root.width * 0.40
                focalX: centerX
                focalY: centerY
                GradientStop { position: 0.0; color: Qt.rgba(root.shownGlowA.r, root.shownGlowA.g, root.shownGlowA.b, 0.52) }
                GradientStop { position: 0.5; color: Qt.rgba(root.shownGlowA.r, root.shownGlowA.g, root.shownGlowA.b, 0.20) }
                GradientStop { position: 1.0; color: Qt.rgba(root.shownGlowA.r, root.shownGlowA.g, root.shownGlowA.b, 0.0) }
            }
            PathSvg { path: "M0 0 L" + root.width + " 0 L" + root.width + " " + root.height + " L0 " + root.height + " Z" }
        }
        ShapePath {
            strokeColor: "transparent"
            fillGradient: RadialGradient {
                centerX: root.width * 0.66
                centerY: root.height * 0.62
                centerRadius: root.width * 0.30
                focalX: centerX
                focalY: centerY
                GradientStop { position: 0.0; color: Qt.rgba(root.shownGlowA.r, root.shownGlowA.g, root.shownGlowA.b, 0.22) }
                GradientStop { position: 1.0; color: Qt.rgba(root.shownGlowA.r, root.shownGlowA.g, root.shownGlowA.b, 0.0) }
            }
            PathSvg { path: "M0 0 L" + root.width + " 0 L" + root.width + " " + root.height + " L0 " + root.height + " Z" }
        }
        ShapePath {
            strokeColor: "transparent"
            fillGradient: RadialGradient {
                centerX: root.width * 0.18
                centerY: root.height * 0.78
                centerRadius: root.width * 0.34
                focalX: centerX
                focalY: centerY
                GradientStop { position: 0.0; color: Qt.rgba(root.shownGlowB.r, root.shownGlowB.g, root.shownGlowB.b, 0.34) }
                GradientStop { position: 0.55; color: Qt.rgba(root.shownGlowB.r, root.shownGlowB.g, root.shownGlowB.b, 0.11) }
                GradientStop { position: 1.0; color: Qt.rgba(root.shownGlowB.r, root.shownGlowB.g, root.shownGlowB.b, 0.0) }
            }
            PathSvg { path: "M0 0 L" + root.width + " 0 L" + root.width + " " + root.height + " L0 " + root.height + " Z" }
        }
    }

    // ---- Artwork ----
    Item {
        id: art
        x: 29 * root.u
        y: 28 * root.u
        width: 281 * root.u
        height: 267 * root.u

        Rectangle {
            id: placeholder
            anchors.fill: parent
            radius: 0.05 * Math.min(width, height)
            visible: cover.status !== Image.Ready
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.darker(root.shownGlowA, 1.9) }
                GradientStop { position: 1; color: "#14100F" }
            }
            Icon {
                anchors.centerIn: parent
                name: "note"
                size: 64 * root.u
                color: Theme.accent
                opacity: 0.4
                strokeWidth: 1.4
            }
        }

        Image {
            id: cover
            anchors.fill: parent
            // The provider crops to this size and rounds the corners (5% of the short side).
            source: root.player && root.player.coverUrl.toString().length > 0
                    ? root.player.coverUrl + "?round=5" : ""
            sourceSize: Qt.size(width * 2, height * 2)
            fillMode: Image.Stretch
            asynchronous: true
            cache: false
            smooth: true
            opacity: status === Image.Ready ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 250 } }
        }
    }

    // ---- Title / artist / album ----
    readonly property real infoX: art.x + art.width + 47 * u
    readonly property real infoW: Math.max(240 * u, Math.min(width - infoX - 29 * u, 340 * u))

    Text {
        x: root.infoX
        y: 94 * root.u - height / 2
        width: root.infoW
        text: root.player ? root.player.title : ""
        elide: Text.ElideRight
        color: Theme.textPrimary
        font.family: Theme.fontFamily
        font.pixelSize: Math.round(28 * root.u)
        font.weight: Font.Medium
    }
    Text {
        x: root.infoX
        y: 130 * root.u - height / 2
        width: root.infoW
        visible: text.length > 0
        text: root.player ? root.player.artist : ""
        elide: Text.ElideRight
        color: "#E6E0DB"
        font.family: Theme.fontFamily
        font.pixelSize: Math.round(15 * root.u)
    }
    Text {
        x: root.infoX
        y: 153 * root.u - height / 2
        width: root.infoW
        visible: text.length > 0
        text: {
            if (!root.player) return ""
            var parts = []
            if (root.player.album.length > 0) parts.push(root.player.album)
            if (root.player.year > 0) parts.push(root.player.year)
            return parts.join(" \u2022 ")
        }
        elide: Text.ElideRight
        color: Theme.textTertiary
        font.family: Theme.fontFamily
        font.pixelSize: Math.round(12.5 * root.u)
    }

    // ---- Transport ----
    Item {
        id: controls
        x: root.infoX + (root.infoW - 290 * root.u) / 2
        y: 224 * root.u - 32 * root.u
        width: 290 * root.u
        height: 64 * root.u

        TransportButton {
            x: 11 * root.u - width / 2
            anchors.verticalCenter: parent.verticalCenter
            size: 40 * root.u
            iconSize: 22 * root.u
            icon: "heart"
            active: root.library ? root.library.currentLiked : false
            filledIcon: active
            enabled: root.library && root.player ? root.player.hasTrack : false
            onClicked: root.library.toggleLikeCurrent()
        }
        TransportButton {
            x: 67 * root.u - width / 2
            anchors.verticalCenter: parent.verticalCenter
            size: 40 * root.u
            iconSize: 22 * root.u
            icon: "previous"
            filledIcon: true
            enabled: root.player ? root.player.hasTrack : false
            onClicked: root.player.previous()
        }
        TransportButton {
            x: 137 * root.u - width / 2
            anchors.verticalCenter: parent.verticalCenter
            big: true
            size: 64 * root.u
            iconSize: 28 * root.u
            icon: root.player && root.player.playing ? "pause" : "play"
            filledIcon: true
            enabled: root.player ? root.player.hasTrack : false
            onClicked: root.player.togglePlay()
        }
        TransportButton {
            x: 207 * root.u - width / 2
            anchors.verticalCenter: parent.verticalCenter
            size: 40 * root.u
            iconSize: 22 * root.u
            icon: "next"
            filledIcon: true
            enabled: root.player ? root.player.hasTrack : false
            onClicked: root.player.next()
        }
        TransportButton {
            x: 267 * root.u - width / 2
            anchors.verticalCenter: parent.verticalCenter
            size: 40 * root.u
            iconSize: 22 * root.u
            icon: "more"
            filledIcon: true
            enabled: root.player ? root.player.hasTrack : false
            onClicked: {
                const p = controls.mapToItem(null, 267 * root.u, 64 * root.u)
                App.openTrackMenu(root.player.currentPath, p.x - 160, p.y)
            }
        }
    }

    // ---- Progress ----
    SeekBar {
        id: seek
        x: root.infoX
        y: 285 * root.u - height / 2
        width: root.infoW
        value: root.player ? root.player.position : 0
        maximum: root.player ? root.player.duration : 0
        fillColor: Theme.accentBright
        onSeekRequested: (seconds) => root.player.seek(seconds)
    }
    Text {
        x: root.infoX
        y: 303 * root.u - height / 2 + 4 * root.u
        text: Format.time(seek.shown)
        color: Theme.textTertiary
        font.family: Theme.fontFamily
        font.pixelSize: Math.round(12 * root.u)
    }
    Text {
        x: root.infoX + root.infoW - width
        y: 303 * root.u - height / 2 + 4 * root.u
        text: root.player && root.player.duration > 0 ? Format.time(root.player.duration) : ""
        color: Theme.textTertiary
        font.family: Theme.fontFamily
        font.pixelSize: Math.round(12 * root.u)
    }

    // ---- Lyrics ----
    Row {
        id: lyricsHeader
        y: 350 * root.u
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 6 * root.u
        visible: root.player ? root.player.lyrics.hasLyrics : false

        Icon { name: "bars"; size: 14 * root.u; color: Theme.textTertiary; anchors.verticalCenter: parent.verticalCenter }
        Text {
            text: root.player && root.player.lyrics.synced ? qsTr("Synced Lyrics") : qsTr("Lyrics")
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: Math.round(12.5 * root.u)
        }
    }

    LyricsView {
        x: 0
        y: 362 * root.u
        width: root.width
        // Tall enough for the design's four lines; a taller window shows more lines below.
        height: Math.max(148 * root.u, Math.min(root.height - 362 * root.u - 64 * root.u, 320 * root.u))
        player: root.player
        u: root.u
    }

    // ---- A live spectrum strip along the bottom edge ----
    SpectrumItem {
        x: 29 * root.u
        width: root.width - 58 * root.u - 150
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14 * root.u
        height: 40 * root.u
        source: root.player
        active: root.visible && root.player && root.player.playing
        style: "strip"
        barCount: Math.max(24, Math.round(width / 5))
        colorLow: Qt.rgba(root.shownAccent.r, root.shownAccent.g, root.shownAccent.b, 0.7)
        colorHigh: Theme.accentBright
        opacity: 0.8
    }

    // ---- Volume ----
    VolumeSlider {
        anchors.right: parent.right
        anchors.rightMargin: 24 * root.u
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 18 * root.u
        width: 130
        value: root.player ? root.player.volume : 1
        fillColor: Theme.accent
        onMoved: (v) => root.player.volume = v
    }
}
