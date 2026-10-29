import QtQuick

// "Download as ...": audio or video, the format and the quality. Covers the page behind it.
Item {
    id: root

    property string what: ""            // shown in the title: a song name, or "12 songs"
    property bool ffmpegFound: true
    property string kind: "audio"
    property string format: "opus"
    property string quality: "best"
    property int height_: 0              // 0 = best
    property string container: "mkv"
    signal accepted(var options)
    signal canceled()

    readonly property bool lossy: format === "mp3" || format === "aac" || format === "vorbis"

    anchors.fill: parent
    visible: false
    z: 50

    function open(label) {
        what = label
        visible = true
    }
    function close() { visible = false }

    // Dimmed backdrop; pressing it closes.
    Rectangle { anchors.fill: parent; color: "#B0000000"; radius: Theme.panelRadius }
    MouseArea { anchors.fill: parent; onClicked: { root.close(); root.canceled() } }

    Rectangle {
        id: box
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 520)
        height: content.height + 48
        radius: 22
        color: Theme.panelBg
        border.width: 1
        border.color: Theme.panelBorder
        MouseArea { anchors.fill: parent }   // keeps clicks inside the box

        Column {
            id: content
            x: 24
            y: 24
            width: box.width - 48
            spacing: 14

            Text {
                width: parent.width
                text: qsTr("Download") + "  \u2022  " + root.what
                elide: Text.ElideRight
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 17
                font.weight: Font.Medium
            }

            Row {
                spacing: 10
                Chip { text: qsTr("Audio"); selected: root.kind === "audio"; onClicked: root.kind = "audio" }
                Chip { text: qsTr("Video"); selected: root.kind === "video"; onClicked: root.kind = "video" }
            }

            // ---- Audio ----
            Column {
                width: parent.width
                spacing: 10
                visible: root.kind === "audio"
                Text { text: qsTr("Format"); color: Theme.textSecondary; font.family: Theme.fontFamily; font.pixelSize: 12 }
                Flow {
                    width: parent.width
                    spacing: 8
                    Repeater {
                        model: [
                            { f: "opus", t: "Opus" }, { f: "m4a", t: "M4A (AAC)" }, { f: "mp3", t: "MP3" }, { f: "flac", t: "FLAC" },
                            { f: "wav", t: "WAV" }, { f: "vorbis", t: "OGG Vorbis" }, { f: "aac", t: "AAC" }, { f: "alac", t: "ALAC" }
                        ]
                        delegate: Chip {
                            required property var modelData
                            text: modelData.t
                            selected: root.format === modelData.f
                            onClicked: root.format = modelData.f
                        }
                    }
                }
                Text {
                    visible: root.lossy
                    text: qsTr("Quality")
                    color: Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                }
                Flow {
                    width: parent.width
                    spacing: 8
                    visible: root.lossy
                    Repeater {
                        model: [{ q: "best", t: qsTr("Best") }, { q: "320", t: "320 kbps" }, { q: "256", t: "256 kbps" }, { q: "192", t: "192 kbps" }, { q: "128", t: "128 kbps" }]
                        delegate: Chip {
                            required property var modelData
                            text: modelData.t
                            selected: root.quality === modelData.q
                            onClicked: root.quality = modelData.q
                        }
                    }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    text: root.format === "opus" || root.format === "m4a"
                          ? qsTr("Keeps YouTube's own audio as it is, with no quality lost to converting.")
                          : (root.format === "flac" || root.format === "wav" || root.format === "alac"
                             ? qsTr("Lossless container: the file is bigger, but it cannot be better than YouTube's source audio.")
                             : qsTr("Converted from YouTube's audio."))
                    color: Theme.textTertiary
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                }
            }

            // ---- Video ----
            Column {
                width: parent.width
                spacing: 10
                visible: root.kind === "video"
                Text { text: qsTr("Quality (the tallest picture you want)"); color: Theme.textSecondary; font.family: Theme.fontFamily; font.pixelSize: 12 }
                Flow {
                    width: parent.width
                    spacing: 8
                    Repeater {
                        model: [0, 2160, 1440, 1080, 720, 480, 360, 240, 144]
                        delegate: Chip {
                            required property int modelData
                            text: modelData === 0 ? qsTr("Best") : modelData + "p"
                            selected: root.height_ === modelData
                            onClicked: root.height_ = modelData
                        }
                    }
                }
                Text { text: qsTr("File type"); color: Theme.textSecondary; font.family: Theme.fontFamily; font.pixelSize: 12 }
                Row {
                    spacing: 8
                    Repeater {
                        model: ["mkv", "mp4", "webm"]
                        delegate: Chip {
                            required property string modelData
                            text: modelData.toUpperCase()
                            selected: root.container === modelData
                            onClicked: root.container = modelData
                        }
                    }
                }
            }

            Text {
                width: parent.width
                visible: !root.ffmpegFound
                wrapMode: Text.WordWrap
                text: qsTr("ffmpeg was not found: converting, joining video with sound and cover art need it. Set its location in Settings.")
                color: "#E8C090"
                font.family: Theme.fontFamily
                font.pixelSize: 11
            }

            Row {
                anchors.right: parent.right
                spacing: 10
                PillButton { text: qsTr("Cancel"); onClicked: { root.close(); root.canceled() } }
                PillButton {
                    text: qsTr("Download")
                    icon: "download"
                    primary: true
                    onClicked: {
                        root.close()
                        root.accepted({ kind: root.kind, format: root.format, quality: root.quality, height: root.height_, container: root.container })
                    }
                }
            }
        }
    }
}
