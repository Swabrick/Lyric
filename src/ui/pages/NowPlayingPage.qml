import QtQuick
import Lyric.UI

// The expanded Now Playing screen (mockup 2): a large stage on the left with
// the song, progress and controls, and the editable "Up Next" list on the right.
// The stage is where video playback will be shown too.
Item {
    id: root

    property var player
    property var library
    property var settings                // SettingsController: "Looping visuals"
    property bool showLyrics: true
    property bool showQueue: true       // the "Up Next" island on the right
    property bool blur: false           // soft artwork blur backdrop (Qt 6.5+, see ArtworkBlur.qml)
    property string visualizerStyle: "strip" // strip | bars | mirror

    readonly property bool hasTrack: player ? player.hasTrack : false
    // The song is chosen but its picture / name are still on their way: the stage shows shimmering placeholders
    // instead of empty space.
    readonly property bool titleLoading: hasTrack && player && player.title === ""
    readonly property bool artLoading: hasTrack && player
        && ((player.coverUrl.toString().length > 0 && backdrop.status !== Image.Ready && backdrop.status !== Image.Error)
            || titleLoading)
    readonly property bool hasPalette: player ? player.hasPalette : false
    readonly property color tint: hasPalette ? player.palette[0] : "#B9774A"
    property color shownTint: tint
    Behavior on shownTint { ColorAnimation { duration: 700 } }

    Row {
        anchors.fill: parent
        spacing: Theme.gutter

        // ---- The stage ----
        Panel {
            id: stage
            width: root.showQueue ? parent.width - Theme.sidePanelWidth - Theme.gutter : parent.width
            height: parent.height
            clip: true

            // Artwork fills the stage, darkened towards the bottom so text stays readable.
            Rectangle {
                anchors.fill: parent
                radius: Theme.panelRadius
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.darker(root.shownTint, 2.4) }
                    GradientStop { position: 1; color: "#0A0C0E" }
                }
            }
            Image {
                id: backdrop
                anchors.fill: parent
                source: root.player && root.player.coverUrl.toString().length > 0 ? root.player.coverUrl + "?round=2" : ""
                sourceSize: Qt.size(width, height)
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                cache: false
                opacity: status === Image.Ready ? (root.blur ? 0.0 : 0.85) : 0
                Behavior on opacity { NumberAnimation { duration: 400 } }
            }
            ShimmerBlock {
                anchors.fill: parent
                radius: Theme.panelRadius
                opacity: 0.5
                visible: root.artLoading
            }
            // With Qt 6.5+ the artwork is shown as a soft blur instead of a hard crop.
            Loader {
                id: blurLoader
                anchors.fill: parent
                active: root.blur
                source: "../ArtworkBlur.qml"
                opacity: 0.9
            }
            // "Looping visuals": a slow, seamless loop in the cover's colours while a song plays.
            LoopingVisual {
                anchors.fill: parent
                colors: root.hasPalette ? root.player.palette : ["#B9774A", "#6A4A8A", "#3A6A8A", "#8A4A5A"]
                running: root.hasTrack && root.player.playing && root.visible && (root.settings ? root.settings.loopingVisuals : false)
                strength: 0.42
                period: 16000
            }
            Binding {
                target: blurLoader.item
                property: "source"
                value: root.player && root.player.coverUrl.toString().length > 0 ? root.player.coverUrl + "?round=0" : ""
                when: blurLoader.item !== null
            }
            Rectangle {
                anchors.fill: parent
                radius: Theme.panelRadius
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Qt.rgba(0, 0, 0, 0.10) }
                    GradientStop { position: 0.45; color: Qt.rgba(0, 0, 0, 0.30) }
                    GradientStop { position: 1.0; color: Qt.rgba(0.02, 0.03, 0.04, 0.96) }
                }
            }

            Row {
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 18
                spacing: 8
                visible: root.hasTrack
                // "Visual: strip": a dark outlined pill with a sparkle and a drop-down arrow; a click picks the next style.
                Rectangle {
                    implicitWidth: visualRow.width + 28
                    implicitHeight: 36
                    width: implicitWidth
                    height: implicitHeight
                    radius: 18
                    color: visualHover.hovered ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(0, 0, 0, 0.35)
                    border.width: 1
                    border.color: Qt.rgba(1, 1, 1, 0.28)
                    Behavior on color { ColorAnimation { duration: Theme.hoverMs } }
                    Row {
                        id: visualRow
                        anchors.centerIn: parent
                        spacing: 8
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "sparkle"; size: 16; color: Theme.textPrimary }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Visual: %1").arg(root.visualizerStyle)
                            color: Theme.textPrimary
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                        }
                        Icon { anchors.verticalCenter: parent.verticalCenter; name: "chevronDown"; size: 14; color: Theme.textSecondary }
                    }
                    HoverHandler { id: visualHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: root.visualizerStyle = root.visualizerStyle === "strip" ? "bars" : (root.visualizerStyle === "bars" ? "mirror" : "strip") }
                }
                Chip {
                    visible: root.player.lyrics.hasLyrics
                    text: qsTr("Lyrics")
                    selected: root.showLyrics
                    onClicked: root.showLyrics = !root.showLyrics
                }
            }

            EmptyState {
                anchors.centerIn: parent
                visible: !root.hasTrack
                icon: "note"
                title: qsTr("Nothing playing")
            }

            // Synced lyrics above the controls, when the song has any.
            LyricsView {
                visible: root.hasTrack && root.showLyrics && root.player.lyrics.hasLyrics
                x: 0
                y: parent.height * 0.14
                width: parent.width
                height: Math.max(120, parent.height - y - 230)
                player: root.player
                u: 1.1
            }

            // A live spectrum is available on the actual Now Playing stage, not only the idle canvas.
            SpectrumItem {
                id: nowSpectrum
                anchors.left: parent.left
                anchors.right: parent.right
                y: parent.height - 270
                height: 112
                anchors.leftMargin: 28
                anchors.rightMargin: 28
                source: root.player
                active: root.hasTrack && root.player.playing && root.visible
                style: root.visualizerStyle
                stars: root.visualizerStyle === "mirror"
                barCount: Math.max(24, Math.min(96, Math.round(width / 14)))
                colorLow: root.hasPalette ? root.player.palette[0] : "#B9774A"
                colorHigh: root.hasPalette ? root.player.palette[Math.min(2, root.player.palette.length - 1)] : "#F8E3CF"
                opacity: 0.82
            }

            // Title, artist, progress, controls.
            Column {
                id: info
                x: 28
                y: parent.height - height - 22
                width: parent.width - 56
                spacing: 0
                visible: root.hasTrack

                Text {
                    width: parent.width
                    visible: !root.titleLoading
                    text: root.player ? root.player.title : ""
                    elide: Text.ElideRight
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: 26
                    font.weight: Font.Medium
                }
                Text {
                    width: parent.width
                    visible: !root.titleLoading
                    topPadding: 4
                    text: root.player ? root.player.artist : ""
                    elide: Text.ElideRight
                    color: Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: 15
                }
                // The name and the artist, while they are still being looked up.
                Item {
                    visible: root.titleLoading
                    width: parent.width
                    height: 36
                    ShimmerBlock { y: 4; width: Math.min(parent.width, 380); height: 26; radius: 9 }
                }
                Item {
                    visible: root.titleLoading
                    width: parent.width
                    height: 25
                    ShimmerBlock { y: 6; width: Math.min(parent.width, 200); height: 15; radius: 7 }
                }
                Item { width: 1; height: 14 }
                SeekBar {
                    id: seek
                    width: parent.width
                    value: root.player ? root.player.position : 0
                    maximum: root.player ? root.player.duration : 0
                    fillColor: Theme.accentBright
                    onSeekRequested: (s) => root.player.seek(s)
                }
                Item {
                    width: parent.width
                    height: 18
                    Text { text: Format.time(seek.shown); color: Theme.textTertiary; font.family: Theme.fontFamily; font.pixelSize: 12 }
                    Text {
                        anchors.right: parent.right
                        text: root.player && root.player.duration > 0 ? Format.time(root.player.duration) : ""
                        color: Theme.textTertiary
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                    }
                }
                Item {
                    width: parent.width
                    height: 70

                    Row {
                        anchors.centerIn: parent
                        spacing: 26
                        ModeButton { anchors.verticalCenter: parent.verticalCenter; player: root.player; kind: "shuffle"; size: 40 }
                        TransportButton { anchors.verticalCenter: parent.verticalCenter; size: 40; icon: "previous"; filledIcon: true; onClicked: root.player.previous() }
                        TransportButton {
                            anchors.verticalCenter: parent.verticalCenter
                            big: true
                            size: 62
                            iconSize: 27
                            icon: root.player && root.player.playing ? "pause" : "play"
                            filledIcon: true
                            ring: true
                            discColor: Qt.rgba(0.05, 0.06, 0.08, 0.55)
                            onClicked: root.player.togglePlay()
                        }
                        TransportButton { anchors.verticalCenter: parent.verticalCenter; size: 40; icon: "next"; filledIcon: true; onClicked: root.player.next() }
                        ModeButton { anchors.verticalCenter: parent.verticalCenter; player: root.player; kind: "repeat"; size: 40 }
                    }
                    VolumeSlider {
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        width: 150
                        value: root.player ? root.player.volume : 1
                        onMoved: (v) => root.player.volume = v
                    }
                    Row {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        TransportButton {
                            size: 38
                            iconSize: 20
                            icon: "more"
                            filledIcon: true
                            onClicked: App.openTrackMenu(root.player.currentPath, stage.width - 260, stage.height - 200)
                        }
                        TransportButton {
                            size: 38
                            iconSize: 20
                            icon: "queue"
                            active: root.showQueue
                            onClicked: root.showQueue = !root.showQueue
                        }
                        TransportButton {
                            size: 38
                            iconSize: 20
                            icon: "fullscreen"
                            onClicked: App.host.toggleFullscreen()
                        }
                    }
                }
            }
        }

        // ---- Up Next ----
        SidePanel {
            visible: root.showQueue
            width: Theme.sidePanelWidth
            height: parent.height
            title: qsTr("Up Next")

            Row {
                anchors.right: parent.right
                y: -34
                spacing: 8
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Autoplay")
                    color: Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                }
                ToggleSwitch {
                    anchors.verticalCenter: parent.verticalCenter
                    checked: root.player ? root.player.autoplay : false
                    onToggled: (on) => root.player.autoplay = on
                }
            }

            Item {
                id: listArea
                x: -8
                width: parent.width + 16
                height: parent.height - 20

                Text {
                    id: deckNote
                    x: 8
                    width: parent.width - 16
                    visible: root.player && root.player.deckSummary.length > 0
                    text: root.player ? root.player.deckSummary : ""
                    elide: Text.ElideRight
                    color: Theme.textTertiary
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                }
                ListView {
                    id: list
                    y: deckNote.visible ? deckNote.height + 6 : 0
                    width: parent.width
                    height: parent.height - y
                    clip: true
                    spacing: 2
                    boundsBehavior: Flickable.StopAtBounds
                    model: root.player ? root.player.queue : null
                    delegate: QueueRow { width: list.width; player: root.player; rowCount: list.count }
                    // Played songs stay above the playing one; keep the playing one in view after each rebuild.
                    Connections {
                        target: root.player ? root.player.queue : null
                        function onItemsReset() {
                            Qt.callLater(function() {
                                if (root.player && root.player.queue.count > 0)
                                    list.positionViewAtIndex(root.player.queue.currentRow, ListView.Beginning)
                            })
                        }
                    }
                    move: Transition { NumberAnimation { properties: "y"; duration: 160 } }
                }
                EmptyState {
                    anchors.centerIn: parent
                    visible: list.count === 0
                    icon: "playlists"
                    title: qsTr("Queue is empty")
                }
            }
        }
    }
}
