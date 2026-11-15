import QtQuick
import QtQuick.Window
import Lyric.UI

// Settings, split into sections (Account, Content & Visuals, Privacy, Playback, Notifications, Connections,
// Offline, Media quality, About & support). The list on the left picks the section shown on the right.
PageFrame {
    id: page
    objectName: "settingsPage"

    property var library
    property var player
    property var settings
    property var sound
    property var glass
    property var media
    property var plugins
    property var youtube
    property var pulse
    property string category: "account"
    title: qsTr("Settings")
    hasSide: false

    // A section that is announced but not built yet.
    component SoonCard: Rectangle {
        property string title: ""
        property string text: ""
        width: parent ? parent.width : 400
        height: soonBody.y + soonBody.height + 18
        radius: 12
        color: Theme.sidePanelBg
        border.width: 1
        border.color: Theme.panelBorder
        Text {
            x: 18; y: 16
            text: parent.title
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 15
            font.weight: Font.Medium
        }
        Rectangle {
            id: soonBadge
            x: 18; y: 46
            width: soonLabel.width + 16
            height: 22
            radius: 11
            color: Theme.pill
            Text { id: soonLabel; anchors.centerIn: parent; text: qsTr("Coming soon"); color: Theme.accent; font.family: Theme.fontFamily; font.pixelSize: 11 }
        }
        Text {
            id: soonBody
            x: 18; y: 76
            width: parent.width - 36
            text: parent.text
            wrapMode: Text.WordWrap
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 12
        }
    }

    // ---- the list of sections ----
    Column {
        id: categoryList
        x: 0
        y: 0
        width: 196
        spacing: 2

        Repeater {
            model: [
            { key: "account", text: qsTr("Account"), icon: "person" },
            { key: "content", text: qsTr("Content & Visuals"), icon: "screen" },
            { key: "privacy", text: qsTr("Privacy"), icon: "key" },
            { key: "playback", text: qsTr("Playback"), icon: "volume" },
            { key: "sound", text: qsTr("Sound"), icon: "bars" },
            { key: "notifications", text: qsTr("Notifications"), icon: "energy" },
            { key: "connections", text: qsTr("Connections"), icon: "discover" },
            { key: "offline", text: qsTr("Offline"), icon: "download" },
            { key: "quality", text: qsTr("Media quality"), icon: "waveform" },
            { key: "about", text: qsTr("About & support"), icon: "settings" }
            ]
            delegate: Rectangle {
                id: catRow
                required property var modelData
                width: categoryList.width
                height: 40
                radius: 10
                color: page.category === modelData.key ? Theme.navActive : (catHover.hovered ? Theme.navHover : "transparent")
                Behavior on color { ColorAnimation { duration: Theme.hoverMs } }
                Rectangle {
                    visible: page.category === catRow.modelData.key
                    width: 2; height: 18; radius: 1
                    anchors.verticalCenter: parent.verticalCenter
                    color: Theme.accentBright
                }
                Icon { x: 14; anchors.verticalCenter: parent.verticalCenter; name: catRow.modelData.icon; size: 17; color: page.category === catRow.modelData.key ? Theme.accentBright : Theme.textSecondary }
                Text {
                    x: 44
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 52
                    text: catRow.modelData.text
                    elide: Text.ElideRight
                    color: page.category === catRow.modelData.key ? Theme.textPrimary : Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: 13
                }
                HoverHandler { id: catHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: page.category = catRow.modelData.key }
            }
        }
    }

    // ---- the section shown ----
    Flickable {
        id: flick
        x: categoryList.width + 22
        y: 0
        width: parent.width - x
        height: parent.height
        contentHeight: column.height + 20
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        // Opening another section starts at its top.
        Connections {
            target: page
            function onCategoryChanged() { flick.contentY = 0 }
        }

        Column {
            id: column
            width: parent.width
            spacing: 14

            Column {
                width: parent.width
                spacing: 14
                visible: page.category === "account"

            SettingsSection {
                title: qsTr("Account")
                subtitle: qsTr("Lyric keeps your profile, library and listening history on this computer. Sign-in and sync are not part of this version.")
                visible: page.settings !== undefined && page.settings !== null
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

            Column {
                width: parent.width
                spacing: 14
                visible: page.category === "content"

            SettingsSection {
                title: qsTr("Visuals")
                visible: page.settings !== undefined && page.settings !== null
                SettingsRow {
                    label: qsTr("Looping visuals")
                    hint: qsTr("A slow, looping ambient picture drawn from the cover's colours moves behind the song while it plays.")
                    ToggleSwitch { checked: page.settings ? page.settings.loopingVisuals : true; onToggled: (on) => page.settings.loopingVisuals = on }
                }
            }
            SettingsSection {
                title: qsTr("Explicit and unavailable songs")
                visible: page.settings !== undefined && page.settings !== null
                SettingsRow {
                    label: qsTr("Allow explicit content")
                    hint: qsTr("Songs with an E tag. When this is off they are skipped. (Online songs carry the tag from the music service; tags on your own files come in a later step.)")
                    ToggleSwitch { checked: page.settings ? page.settings.allowExplicit : true; onToggled: (on) => page.settings.allowExplicit = on }
                }
                SettingsRow {
                    label: qsTr("Show unplayable songs")
                    hint: qsTr("Lists songs whose file has gone missing (greyed out) instead of hiding them.")
                    ToggleSwitch { checked: page.settings ? page.settings.showUnplayable : false; onToggled: (on) => page.settings.showUnplayable = on }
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

            Column {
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


            }
            }

            Column {
                width: parent.width
                spacing: 14
                visible: page.category === "privacy"

            SettingsSection {
                title: qsTr("Lyric Pulse")
                visible: page.pulse !== undefined && page.pulse !== null
                SettingsRow {
                    label: qsTr("Learn from what I play")
                    hint: qsTr("Lyric remembers which songs you finish, skip or dislike, only on this computer, and uses that to choose better songs for Song Radio. Turn it off and nothing new is remembered.")
                    ToggleSwitch { checked: page.pulse ? page.pulse.learning : true; onToggled: (on) => page.pulse.learning = on }
                }
                SettingsRow {
                    label: page.pulse ? qsTr("%n listening event(s) remembered", "", page.pulse.rememberedEvents) : ""
                    hint: qsTr("Clears everything Pulse has learned from your listening. Your library, playlists and downloads are not touched.")
                    PillButton { text: qsTr("Clear"); icon: "close"; onClicked: page.pulse.clearLearning() }
                }
            }
            }

            Column {
                width: parent.width
                spacing: 14
                visible: page.category === "playback"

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
                    label: qsTr("Gapless playback")
                    hint: qsTr("Removes the pause between songs. Turn it off to leave a short silence between them (a crossfade, if set, still overlaps them).")
                    ToggleSwitch { checked: page.settings ? page.settings.gapless : true; onToggled: (on) => page.settings.gapless = on }
                }
                SettingsRow {
                    label: qsTr("Mono audio")
                    hint: qsTr("Plays the same sound in both ears: helpful with one earphone, one speaker, or hearing in one ear.")
                    ToggleSwitch { checked: page.settings ? page.settings.monoAudio : false; onToggled: (on) => page.settings.monoAudio = on }
                }
                SettingsRow {
                    label: qsTr("Device broadcast status")
                    hint: qsTr("Lets other apps and the system (media keys, lock screen, Bluetooth displays) see what is playing. Off: they only get play, pause and skip.")
                    ToggleSwitch { checked: page.settings ? page.settings.broadcastStatus : true; onToggled: (on) => page.settings.broadcastStatus = on }
                }
                SettingsRow {
                    label: qsTr("Reset play history")
                    hint: qsTr("Starts the current shuffle over, so every song can play again.")
                    PillButton { text: qsTr("Reset"); onClicked: page.player.resetShuffleHistory() }
                }
            }
            SettingsSection {
                title: qsTr("Online listening")
                visible: page.youtube !== undefined && page.youtube !== null
                SettingsRow {
                    label: qsTr("Keep playing similar songs")
                    hint: qsTr("When an online list is about to end, add more songs like the last one (the service's song radio). Online listening never switches to your own library.")
                    ToggleSwitch { checked: page.youtube ? page.youtube.onlineAutoplay : true; onToggled: (on) => page.youtube.onlineAutoplay = on }
                }
                SettingsRow {
                    label: qsTr("Skip non-music parts")
                    hint: qsTr("Leave out spoken intros, sponsor reads and promotions in online songs, using the community-made SponsorBlock database. Transitions are timed on the song that is left, so a fade never plays over a skipped part.")
                    ToggleSwitch { checked: page.youtube ? page.youtube.skipNonMusic : true; onToggled: (on) => page.youtube.skipNonMusic = on }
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
                          ? qsTr("Smart analyses each song in the background (and remembers it), lines up beats and phrases, and keeps vocals from colliding.")
                          : qsTr("Simple: a plain equal-power crossfade.")
                    SegmentedControl {
                        options: [{ value: "simple", text: qsTr("Simple") }, { value: "smart", text: qsTr("Smart") }]
                        current: page.settings ? page.settings.transitionMode : "simple"
                        onPicked: (v) => page.settings.transitionMode = v
                    }
                }
                SettingsRow {
                    visible: page.settings && page.settings.transitionMode === "smart"
                    label: qsTr("Transition intelligence")
                    hint: !page.settings ? "" : page.settings.transitionIntelligence === "strict"
                          ? qsTr("Strict: two lead vocals are never heard together. When Lyric cannot be sure, it makes a short, clean handoff.")
                          : page.settings.transitionIntelligence === "balanced"
                          ? qsTr("Balanced: avoids vocal collisions, follows beats and phrases, and only blends for long when it is safe.")
                          : qsTr("Off: transitions are timed from beats and keys only.")
                    SegmentedControl {
                        options: [{ value: "off", text: qsTr("Off") }, { value: "balanced", text: qsTr("Balanced") }, { value: "strict", text: qsTr("Strict") }]
                        current: page.settings ? page.settings.transitionIntelligence : "balanced"
                        onPicked: (v) => page.settings.transitionIntelligence = v
                    }
                }
                SettingsRow {
                    visible: page.settings && page.settings.transitionMode === "smart" && page.settings.transitionIntelligence !== "off"
                    label: qsTr("Transition length")
                    hint: qsTr("How long blends tend to be. Adaptive makes busy, energetic songs shorter and calm ones longer.")
                    SegmentedControl {
                        options: [{ value: "short", text: qsTr("Short") }, { value: "balanced", text: qsTr("Balanced") }, { value: "long", text: qsTr("Long") }, { value: "adaptive", text: qsTr("Adaptive") }]
                        current: page.settings ? page.settings.transitionLength : "balanced"
                        onPicked: (v) => page.settings.transitionLength = v
                    }
                }
                SettingsRow {
                    visible: page.settings && page.settings.transitionMode === "smart" && page.settings.transitionIntelligence !== "off"
                    label: qsTr("Transition style")
                    hint: qsTr("Automatic picks per song change. The others lean the choice toward vocals staying clear, locked beats, or long, spacious blends.")
                    SegmentedControl {
                        options: [{ value: "auto", text: qsTr("Automatic") }, { value: "vocal", text: qsTr("Vocal-safe") }, { value: "beat", text: qsTr("Beat-led") }, { value: "atmospheric", text: qsTr("Atmospheric") }]
                        current: page.settings ? page.settings.transitionStyle : "auto"
                        onPicked: (v) => page.settings.transitionStyle = v
                    }
                }
                SettingsRow {
                    visible: page.settings && page.settings.transitionMode === "smart" && page.settings.transitionIntelligence !== "off"
                    label: qsTr("Protect lead vocals")
                    hint: qsTr("Keep one singer from talking over another. Needs the vocal analysis, which Lyric does in the background and remembers.")
                    ToggleSwitch { checked: page.settings ? page.settings.vocalProtection : true; onToggled: (on) => page.settings.vocalProtection = on }
                }
                SettingsRow {
                    visible: page.settings && page.settings.lastTransition.length > 0
                    label: qsTr("Last transition")
                    hint: page.settings ? page.settings.lastTransitionDetail : ""
                    Text {
                        text: page.settings ? page.settings.lastTransition : ""
                        color: Theme.accentBright
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                    }
                }
                SettingsRow {
                    label: qsTr("Crossfade length")
                    hint: page.settings && page.settings.transitionMode === "smart" && page.settings.transitionIntelligence !== "off"
                          ? qsTr("Used for plain crossfades. With transition intelligence on, Lyric chooses each length itself.") : ""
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
                    label: qsTr("Loudness balance")
                    hint: qsTr("Evens out quiet and loud songs in every transition mode. Set it up under Sound \u203A Listening level.")
                    PillButton { text: qsTr("Open"); onClicked: { page.category = "sound" } }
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

            }

            Column {
                width: parent.width
                spacing: 14
                visible: page.category === "sound"

            SoundPanel {
                width: parent.width
                sound: page.sound
                active: page.category === "sound"
            }
            }

            Column {
                width: parent.width
                spacing: 14
                visible: page.category === "notifications"

            SoonCard {
                title: qsTr("Notifications")
                text: qsTr("Choose which song pop-ups and tray messages you see. Coming soon.")
            }
            }

            Column {
                width: parent.width
                spacing: 14
                visible: page.category === "connections"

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

            SettingsSection {
                title: qsTr("Online music")
                subtitle: page.youtube ? page.youtube.toolStatus : ""
                visible: page.youtube !== undefined && page.youtube !== null

                SettingsRow {
                    label: qsTr("yt-dlp")
                    hint: page.youtube && page.youtube.extractorFound
                          ? page.youtube.extractorPath + (page.youtube.extractorVersion.length > 0 ? "  \u2022  " + page.youtube.extractorVersion : "")
                          : qsTr("Not found. It finds online songs and videos; Lyric cannot play or download them without it.")
                    PillButton {
                        text: !page.youtube ? "" : (page.youtube.toolBusy ? qsTr("Working...") : (page.youtube.extractorFound ? qsTr("Update") : qsTr("Install")))
                        primary: page.youtube && !page.youtube.extractorFound
                        enabled: page.youtube && !page.youtube.toolBusy
                        onClicked: page.youtube.extractorFound ? page.youtube.updateExtractor() : page.youtube.installExtractor()
                    }
                }
                SettingsRow {
                    label: qsTr("Fast look-ups")
                    hint: page.youtube ? page.youtube.helperStatus : ""
                    Text {
                        text: page.youtube && page.youtube.helperReady ? qsTr("Running") : qsTr("Not in use")
                        color: page.youtube && page.youtube.helperReady ? Theme.accentBright : "#E8C090"
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                    }
                }
                SettingsRow {
                    label: qsTr("ffmpeg")
                    hint: page.youtube && page.youtube.ffmpegFound
                          ? page.youtube.ffmpegPath
                          : qsTr("Not found. Needed to convert audio, join video with sound and put cover art in files. Install it (winget install ffmpeg) or place ffmpeg.exe next to lyric.exe.")
                    Text {
                        text: page.youtube && page.youtube.ffmpegFound ? qsTr("Found") : qsTr("Missing")
                        color: page.youtube && page.youtube.ffmpegFound ? Theme.accentBright : "#E8C090"
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                    }
                    PillButton { text: qsTr("Check again"); onClicked: page.youtube.checkTools() }
                }
                SettingsRow {
                    label: qsTr("Streaming")
                    hint: page.youtube && page.youtube.httpsStreaming
                          ? qsTr("Songs play while they download.")
                          : qsTr("This build of FFmpeg cannot open https addresses, so songs cannot be streamed (downloads still work).")
                    Text {
                        text: page.youtube && page.youtube.httpsStreaming ? qsTr("Ready") : qsTr("Not available")
                        color: page.youtube && page.youtube.httpsStreaming ? Theme.accentBright : "#E8C090"
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                    }
                }
                SettingsRow {
                    label: qsTr("Use a browser login")
                    hint: qsTr("Optional. Lets age-restricted videos play and uses your account's quality. The browser must be signed in to the music service.")
                    SegmentedControl {
                        options: [{ value: "", text: qsTr("None") }, { value: "chrome", text: "Chrome" }, { value: "edge", text: "Edge" }, { value: "firefox", text: "Firefox" }, { value: "brave", text: "Brave" }]
                        current: page.youtube ? page.youtube.cookiesBrowser : ""
                        onPicked: (v) => page.youtube.cookiesBrowser = v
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

            }

            Column {
                width: parent.width
                spacing: 14
                visible: page.category === "offline"

            SettingsSection {
                title: qsTr("Downloads")
                visible: page.youtube !== undefined && page.youtube !== null
                SettingsRow {
                    label: qsTr("Downloads folder")
                    hint: page.youtube ? page.youtube.downloadFolder : ""
                    PillButton { text: qsTr("Open"); icon: "folder"; onClicked: page.youtube.openDownloadsFolder() }
                }
            }
            SoonCard {
                title: qsTr("Offline")
                text: qsTr("Offline playlists, storage limits and download rules are coming soon.")
            }
            }

            Column {
                width: parent.width
                spacing: 14
                visible: page.category === "quality"

            SoonCard {
                title: qsTr("Media quality")
                text: qsTr("Streaming quality, download quality and data saver options are coming soon.")
            }
            }

            Column {
                width: parent.width
                spacing: 14
                visible: page.category === "about"

            SettingsSection {
                title: qsTr("About Lyric")
                subtitle: qsTr("Lyric Media Engine: a desktop music and video player written in C++20 with Qt 6. It is a personal project and plays your own files and online music for personal use.")
                SettingsRow { label: qsTr("Playback"); hint: qsTr("FFmpeg decoding, 10-band equalizer, crossfeed, loudness-matched crossfades; libmpv for video."); Item { width: 1; height: 1 } }
            }
            SettingsSection {
                title: qsTr("Support")
                visible: page.youtube !== undefined && page.youtube !== null
                SettingsRow {
                    label: qsTr("Test online features")
                    hint: page.youtube && page.youtube.diagnosticReport.length > 0
                          ? page.youtube.diagnosticReport
                          : qsTr("Checks yt-dlp, ffmpeg, https, a picture, and how long finding and starting a song takes.")
                    PillButton {
                        text: page.youtube && page.youtube.diagnosing ? qsTr("Testing...") : qsTr("Run test")
                        enabled: page.youtube && !page.youtube.diagnosing
                        onClicked: page.youtube.diagnose()
                    }
                }
                SettingsRow {
                    visible: page.youtube && page.youtube.streamLog.length > 0
                    label: qsTr("Recent streams")
                    hint: page.youtube ? page.youtube.streamLog.slice(-6).join("\n") : ""
                }
                SettingsRow {
                    label: qsTr("If Discover shows nothing")
                    hint: qsTr("Saves exactly what the service answered, so the page can be fixed if it changed its format.")
                    PillButton { text: qsTr("Save feed details"); onClicked: page.youtube.saveFeedDiagnostics() }
                }
            }
            SoonCard {
                title: qsTr("Support")
                text: qsTr("Help pages and a way to send feedback are coming soon.")
            }
            }
        }
    }
}
