import QtQuick
import QtQuick.Window
import Lyric.UI

// Settings. For now: the music library (which folders are scanned).
PageFrame {
    id: page

    property var library
    property var player
    property var settings
    property var glass
    property var media
    property var plugins
    title: qsTr("Settings")
    hasSide: false

    Flickable {
        anchors.fill: parent
        contentHeight: column.height + 20
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: column
            width: parent.width
            spacing: 14

            Text {
                text: qsTr("Music library")
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 16
                font.weight: Font.Medium
            }
            Text {
                width: parent.width
                wrapMode: Text.WordWrap
                text: qsTr("Lyric scans these folders (including sub-folders) and keeps the library up to date each time it starts.")
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }

            Repeater {
                model: page.library ? page.library.folders : []
                delegate: Rectangle {
                    required property string modelData
                    width: column.width
                    height: 44
                    radius: 10
                    color: Theme.pill

                    Icon { x: 14; anchors.verticalCenter: parent.verticalCenter; name: "folder"; size: 18; color: Theme.accent }
                    Text {
                        x: 44
                        width: parent.width - 44 - 52
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData
                        elide: Text.ElideMiddle
                        color: Theme.textPrimary
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                    }
                    Item {
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: 32
                        height: 32
                        Icon { anchors.centerIn: parent; name: "trash"; size: 17; color: removeHover.hovered ? Theme.accentBright : Theme.textSecondary }
                        HoverHandler { id: removeHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: page.library.removeFolder(modelData) }
                    }
                }
            }

            Text {
                visible: page.library && page.library.folders.length === 0
                text: qsTr("No folders yet.")
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 13
            }

            Row {
                spacing: 10
                PillButton { text: qsTr("Add music folder"); icon: "folder"; primary: true; onClicked: App.addMusicFolder() }
                PillButton {
                    text: page.library && page.library.scanning ? qsTr("Stop scanning") : qsTr("Rescan now")
                    enabled: page.library && (page.library.scanning || page.library.folders.length > 0)
                    onClicked: page.library.scanning ? page.library.cancelScan() : page.library.rescan()
                }
            }

            // Progress while scanning, otherwise what the last scan did.
            Column {
                width: parent.width
                spacing: 8
                visible: page.library && (page.library.scanning || page.library.lastScanSummary.length > 0)

                Rectangle {
                    visible: page.library && page.library.scanning
                    width: parent.width
                    height: 4
                    radius: 2
                    color: Qt.rgba(1, 1, 1, 0.12)
                    Rectangle {
                        height: parent.height
                        radius: 2
                        width: parent.width * (page.library ? page.library.scanProgress : 0)
                        color: Theme.accent
                        Behavior on width { NumberAnimation { duration: 120 } }
                    }
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: page.library ? (page.library.scanning ? page.library.scanStatus : page.library.lastScanSummary) : ""
                    color: Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                }
            }

            Text {
                text: page.library ? qsTr("%n song(s) in the library", "", page.library.trackCount) : ""
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }

            Item { width: 1; height: 6 }

            // ---- Playing ----
            SettingsSection {
                title: qsTr("Playing")
                visible: page.player !== undefined && page.player !== null
                SettingsRow {
                    label: qsTr("Shuffle")
                    hint: page.player && page.player.deckSummary.length > 0 ? page.player.deckSummary : qsTr("Songs don't repeat until the whole list has played, even after a restart.")
                    ToggleSwitch { checked: page.player ? page.player.shuffle : false; onToggled: (on) => page.player.shuffle = on }
                }
                SettingsRow {
                    label: qsTr("Repeat")
                    SegmentedControl {
                        options: [{ value: "off", text: qsTr("Off") }, { value: "all", text: qsTr("All") }, { value: "one", text: qsTr("One") }]
                        current: page.player ? page.player.repeat : "off"
                        onPicked: (v) => page.player.repeat = v
                    }
                }
                SettingsRow {
                    label: qsTr("Autoplay")
                    hint: qsTr("When an album or playlist ends, carry on with a shuffle of your whole library.")
                    ToggleSwitch { checked: page.player ? page.player.autoplay : false; onToggled: (on) => page.player.autoplay = on }
                }
                SettingsRow {
                    label: qsTr("Reset play history")
                    hint: qsTr("Starts the current shuffle over, so every song can play again.")
                    PillButton { text: qsTr("Reset"); onClicked: page.player.resetShuffleHistory() }
                }
            }

            // ---- Transitions ----
            SettingsSection {
                title: qsTr("Transitions")
                subtitle: qsTr("How one song flows into the next.")
                visible: page.settings !== undefined && page.settings !== null
                SettingsRow {
                    label: qsTr("Mode")
                    hint: page.settings && page.settings.transitionMode === "smart"
                          ? qsTr("Smart analyses each song (the first one waits a moment), matches loudness and lines up beats.")
                          : qsTr("Simple: a plain equal-power crossfade.")
                    SegmentedControl {
                        options: [{ value: "simple", text: qsTr("Simple") }, { value: "smart", text: qsTr("Smart") }]
                        current: page.settings ? page.settings.transitionMode : "simple"
                        onPicked: (v) => page.settings.transitionMode = v
                    }
                }
                SettingsRow {
                    label: qsTr("Crossfade length")
                    Row {
                        spacing: 10
                        Slider01 {
                            width: 150
                            value: page.settings ? page.settings.crossfadeSeconds / 12 : 0
                            onMoved: (v) => page.settings.crossfadeSeconds = Math.round(v * 12 * 2) / 2
                        }
                        Text {
                            width: 44
                            anchors.verticalCenter: parent.verticalCenter
                            text: page.settings ? (page.settings.crossfadeSeconds === 0 ? qsTr("Off") : page.settings.crossfadeSeconds.toFixed(1) + " s") : ""
                            color: Theme.textSecondary
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                        }
                    }
                }
                SettingsRow {
                    label: qsTr("Match loudness")
                    hint: qsTr("Brings songs to the same loudness (EBU R128). Smart mode only.")
                    enabled: page.settings && page.settings.transitionMode === "smart"
                    opacity: enabled ? 1 : 0.45
                    ToggleSwitch { checked: page.settings ? page.settings.loudnessMatching : false; onToggled: (on) => page.settings.loudnessMatching = on }
                }
                SettingsRow {
                    label: qsTr("Target loudness")
                    enabled: page.settings && page.settings.transitionMode === "smart" && page.settings.loudnessMatching
                    opacity: enabled ? 1 : 0.45
                    Row {
                        spacing: 10
                        Slider01 {
                            width: 150
                            value: page.settings ? (page.settings.targetLufs + 30) / 22 : 0
                            onMoved: (v) => page.settings.targetLufs = Math.round(-30 + v * 22)
                        }
                        Text {
                            width: 56
                            anchors.verticalCenter: parent.verticalCenter
                            text: page.settings ? page.settings.targetLufs.toFixed(0) + " LUFS" : ""
                            color: Theme.textSecondary
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                        }
                    }
                }
                SettingsRow {
                    label: qsTr("Beat-matched fades")
                    hint: qsTr("When two songs have the same tempo the fade starts on a beat. Smart mode only.")
                    enabled: page.settings && page.settings.transitionMode === "smart"
                    opacity: enabled ? 1 : 0.45
                    ToggleSwitch { checked: page.settings ? page.settings.beatSync : false; onToggled: (on) => page.settings.beatSync = on }
                }
            }

            // ---- Equalizer ----
            SettingsSection {
                id: eqSection
                title: qsTr("Equalizer")
                visible: page.settings !== undefined && page.settings !== null
                SettingsRow {
                    label: qsTr("Enabled")
                    hint: page.settings ? qsTr("Preset: %1").arg(page.settings.eqPreset) : ""
                    ToggleSwitch { checked: page.settings ? page.settings.eqEnabled : false; onToggled: (on) => page.settings.eqEnabled = on }
                }
                Flow {
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: page.settings ? page.settings.eqPresetNames : []
                        delegate: Chip {
                            required property string modelData
                            text: modelData
                            selected: page.settings && page.settings.eqPreset === modelData
                            onClicked: page.settings.applyEqPreset(modelData)
                        }
                    }
                }
                Item { width: 1; height: 8 }
                Row {
                    id: eqBands
                    width: parent.width
                    opacity: page.settings && page.settings.eqEnabled ? 1 : 0.45
                    Repeater {
                        model: 10
                        delegate: EqSlider {
                            required property int index
                            width: eqBands.width / 10
                            value: page.settings ? page.settings.eqGains[index] : 0
                            label: page.settings ? page.settings.eqBandLabels[index] : ""
                            onMoved: (db) => page.settings.setEqGain(index, db)
                        }
                    }
                }
            }

            // ---- Headphones ----
            SettingsSection {
                title: qsTr("Headphones")
                visible: page.settings !== undefined && page.settings !== null
                SettingsRow {
                    label: qsTr("Crossfeed (Bauer BS2B)")
                    hint: qsTr("Blends a little of each ear into the other, which is less tiring on headphones. Leave off for speakers.")
                    SegmentedControl {
                        options: [{ value: "off", text: qsTr("Off") }, { value: "weak", text: qsTr("Weak") }, { value: "normal", text: qsTr("Normal") }, { value: "strong", text: qsTr("Strong") }]
                        current: page.settings ? page.settings.crossfeed : "off"
                        onPicked: (v) => page.settings.crossfeed = v
                    }
                }
            }

            // ---- Idle screen ----
            SettingsSection {
                title: qsTr("Idle screen")
                visible: page.settings !== undefined && page.settings !== null
                SettingsRow {
                    label: qsTr("Show the spectrum after")
                    hint: qsTr("While music plays and you haven't touched anything.")
                    SegmentedControl {
                        options: [{ value: "0", text: qsTr("Never") }, { value: "10", text: "10 s" }, { value: "20", text: "20 s" }, { value: "60", text: "1 min" }, { value: "180", text: "3 min" }]
                        current: page.settings ? String(page.settings.idleSeconds) : "20"
                        onPicked: (v) => page.settings.idleSeconds = Number(v)
                    }
                }
            }

            // ---- Window material ----
            SettingsSection {
                title: qsTr("Appearance")
                subtitle: page.glass ? page.glass.platformNote : ""
                visible: page.settings !== undefined && page.settings !== null && page.glass !== undefined && page.glass !== null
                SettingsRow {
                    label: qsTr("Window material")
                    hint: page.glass && page.glass.supported ? qsTr("Lets the desktop show through the panels.") : qsTr("Not available on this computer.")
                    enabled: page.glass && page.glass.supported
                    opacity: enabled ? 1 : 0.45
                    SegmentedControl {
                        options: [{ value: "solid", text: qsTr("Solid") }, { value: "mica", text: "Mica" }, { value: "acrylic", text: "Acrylic" }]
                        current: page.glass ? page.glass.mode : "solid"
                        onPicked: (v) => page.settings.windowMaterial = v
                    }
                }
            }

            // ---- System media controls ----
            SettingsSection {
                title: qsTr("System media controls")
                visible: page.media !== undefined && page.media !== null
                SettingsRow {
                    label: page.media ? page.media.backend : ""
                    hint: page.media ? page.media.description : ""
                    Text {
                        text: page.media && page.media.active ? qsTr("Active") : qsTr("Not active")
                        color: page.media && page.media.active ? Theme.accentBright : Theme.textTertiary
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                    }
                }
            }

            // ---- Plugins ----
            SettingsSection {
                title: qsTr("Plugins")
                subtitle: page.plugins ? page.plugins.summary : ""
                visible: page.plugins !== undefined && page.plugins !== null
                Repeater {
                    model: page.plugins ? page.plugins.plugins : []
                    delegate: SettingsRow {
                        required property var modelData
                        label: modelData.name + (modelData.loaded ? "  ·  " + modelData.type : "")
                        hint: modelData.loaded
                              ? ((modelData.author.length > 0 ? modelData.author + " · " : "") + qsTr("version %1").arg(modelData.version) + (modelData.type === "Audio filter" ? "" : " · " + qsTr("nothing to plug into yet")))
                              : qsTr("Could not load: %1").arg(modelData.error)
                        ToggleSwitch {
                            enabled: modelData.loaded
                            checked: modelData.loaded && modelData.enabled
                            onToggled: (on) => page.plugins.setEnabled(modelData.name, on)
                        }
                    }
                }
                SettingsRow {
                    label: qsTr("Plugin folder")
                    hint: page.plugins ? page.plugins.folder : ""
                    Row {
                        spacing: 8
                        PillButton { text: qsTr("Open"); icon: "folder"; onClicked: page.plugins.openFolder() }
                        PillButton { text: qsTr("Rescan"); onClicked: page.plugins.rescan() }
                    }
                }
                SettingsRow {
                    label: qsTr("Stream sources")
                    hint: page.plugins ? qsTr("Where the player can read from: %1. More can be added by plugins later.").arg(page.plugins.streamSchemes.join(", ")) : ""
                    Item { width: 1; height: 1 }
                }
            }

            // ---- Profile ----
            SettingsSection {
                title: qsTr("Profile")
                visible: page.settings !== undefined && page.settings !== null
                SettingsRow {
                    label: page.settings && page.settings.profileName.length > 0 ? page.settings.profileName : qsTr("No name set")
                    hint: qsTr("Shown in the top corner. Stays on this computer.")
                    PillButton { text: qsTr("Edit"); icon: "person"; onClicked: App.editProfile() }
                }
            }
        }
    }
}
