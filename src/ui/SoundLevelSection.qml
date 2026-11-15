import QtQuick
import Lyric.UI

// Sound > Listening level: Track Loudness Balance, headroom and the safety ceiling, and what is happening to the
// song that is playing right now.
Column {
    id: sec
    property var sound
    width: parent ? parent.width : 600
    spacing: 14

    readonly property var status: sound ? sound.levelStatus : ({})
    readonly property string mode: sound ? sound.levelMode : "balanced"
    // (the sum only makes the binding follow those values; levelPreset() uses the controller's current settings)
    readonly property var preset: sound ? (sound.levelCeiling + sound.levelTarget + sound.levelMaxBoost + sound.levelMaxCut, sound.levelPreset(mode)) : ({ target: -16, boost: 6, cut: 12, ceiling: -1 })
    function signed(v, d) { return (v > 0 ? "+" : v < 0 ? "\u2212" : "") + Math.abs(v).toFixed(d === undefined ? 1 : d) }

    SettingsSection {
        title: qsTr("Track loudness balance")
        subtitle: qsTr("Evens out the volume of different songs so you do not reach for the volume knob. It changes a whole song's level by a bounded amount; it does not squash the dynamics, and it is separate from your volume.")

        SegmentedControl {
            options: [{ value: "off", text: qsTr("Off") }, { value: "balanced", text: qsTr("Balanced") }, { value: "strong", text: qsTr("Strong") }, { value: "night", text: qsTr("Night") }, { value: "custom", text: qsTr("Custom") }]
            current: sec.mode
            onPicked: (v) => sec.sound.levelMode = v
        }
        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            text: sec.mode === "off" ? qsTr("Every song plays at its own level.")
                : sec.mode === "balanced" ? qsTr("A comfortable everyday level with modest changes. Best for most listening.")
                : sec.mode === "strong" ? qsTr("Songs land close together and a little louder. The safety limiter may take the last decibel or two.")
                : sec.mode === "night" ? qsTr("Quieter, with extra headroom: good late in the evening or at low volumes.")
                : qsTr("Your own target and limits.")
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 12
        }
        Text {
            visible: sec.mode !== "off"
            width: parent.width
            wrapMode: Text.WordWrap
            text: qsTr("Target %1 LUFS  \u00B7  up to %2 dB boost  \u00B7  up to %3 dB cut  \u00B7  peaks stay under %4 dBTP")
                  .arg(sec.preset.target.toFixed(0)).arg(sec.signed(sec.preset.boost, 0)).arg(sec.signed(-sec.preset.cut, 0)).arg(sec.preset.ceiling.toFixed(1))
            color: Theme.textSecondary
            font.family: Theme.fontFamily
            font.pixelSize: 12
        }

        SoundSliderRow {
            visible: sec.mode === "custom"
            label: qsTr("Target loudness")
            hint: qsTr("The level songs are brought to. Streaming services use about -14 to -16.")
            from: -30; to: -8; decimals: 0; suffix: " LUFS"
            value: sec.sound ? sec.sound.levelTarget : -16
            onEdited: (v) => sec.sound.levelTarget = Math.round(v)
        }
        SoundSliderRow {
            visible: sec.mode === "custom"
            label: qsTr("Most it may boost")
            from: 0; to: 12; decimals: 0; suffix: " dB"
            value: sec.sound ? sec.sound.levelMaxBoost : 6
            onEdited: (v) => sec.sound.levelMaxBoost = Math.round(v)
        }
        SoundSliderRow {
            visible: sec.mode === "custom"
            label: qsTr("Most it may cut")
            from: 0; to: 24; decimals: 0; suffix: " dB"
            value: sec.sound ? sec.sound.levelMaxCut : 12
            onEdited: (v) => sec.sound.levelMaxCut = Math.round(v)
        }
        SettingsRow {
            label: qsTr("Keep albums as they were mixed")
            hint: qsTr("Songs from one folder share one gain, so the quiet and loud moments of an album stay in proportion. Streams are balanced one by one.")
            enabled: sec.mode !== "off"
            opacity: enabled ? 1 : 0.45
            ToggleSwitch { checked: sec.sound ? sec.sound.levelAlbum : false; onToggled: (on) => sec.sound.levelAlbum = on }
        }
    }

    SettingsSection {
        title: qsTr("Playing now")
        Item {
            width: parent.width
            height: nowColumn.height
            Column {
                id: nowColumn
                width: parent.width
                spacing: 8
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: !sec.status.hasSong ? qsTr("Nothing is playing") : sec.status.song
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: 14
                    font.weight: Font.Medium
                }
                Text {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    visible: sec.status.hasSong
                    text: !sec.status.active ? qsTr("Loudness balance is off: this song plays at its own level.")
                        : sec.status.pending ? qsTr("Measuring this song\u2026 it plays as it is and eases to its level in a moment.")
                        : !sec.status.measured ? qsTr("This song cannot be measured (for example a live stream), so it plays as it is.")
                        : sec.status.limit === "peak protection" ? qsTr("Boost held back so the loudest peaks stay under the ceiling.")
                        : sec.status.limit === "boost limit" ? qsTr("This song is quieter than the boost limit allows for. It was raised as far as the limit lets it.")
                        : sec.status.limit === "cut limit" ? qsTr("This song is very loud; it was lowered as far as the cut limit lets it.")
                        : sec.status.limit === "too quiet or short to measure" ? qsTr("Too quiet or too short to measure reliably, so it plays as it is.")
                        : qsTr("Brought to the target level.")
                    color: Theme.textTertiary
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                }
                SoundMeter {
                    visible: sec.status.hasSong && sec.status.active && sec.status.measured
                    width: parent.width
                    from: -40; to: -6
                    value: sec.status.integratedLufs
                    mark: sec.status.targetLufs
                    label: qsTr("Song loudness   (mark: target)")
                    valueText: sec.status.integratedLufs !== undefined ? sec.status.integratedLufs.toFixed(1) + " LUFS" : ""
                }
                Row {
                    visible: sec.status.hasSong && sec.status.active && sec.status.measured
                    spacing: 26
                    Repeater {
                        model: [
                            { k: qsTr("Applied"), v: sec.signed(sec.status.appliedDb) + " dB" },
                            { k: qsTr("Wanted"), v: sec.signed(sec.status.wantedDb) + " dB" },
                            { k: qsTr("True peak"), v: (sec.status.truePeakDbtp !== undefined ? sec.status.truePeakDbtp.toFixed(1) : "") + " dBTP" },
                            { k: qsTr("Range"), v: sec.status.loudnessRangeLu !== undefined ? sec.status.loudnessRangeLu.toFixed(1) + " LU" : "" }
                        ]
                        delegate: Column {
                            required property var modelData
                            spacing: 2
                            Text { text: modelData.k; color: Theme.textTertiary; font.family: Theme.fontFamily; font.pixelSize: 11 }
                            Text { text: modelData.v; color: Theme.textPrimary; font.family: Theme.fontFamily; font.pixelSize: 13 }
                        }
                    }
                }
                Text {
                    visible: sec.status.hasSong && sec.status.albumApplied
                    text: qsTr("Album mode: this song uses its album's gain.")
                    color: Theme.accent
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                }
            }
        }
    }

    SettingsSection {
        title: qsTr("Headroom and peaks")
        SettingsRow {
            label: qsTr("Automatic headroom")
            hint: qsTr("When the equalizer or Bass Studio boosts the sound, lower the level before them by as much as they can add, so a boost never runs into clipping.")
            ToggleSwitch { checked: sec.sound ? sec.sound.autoHeadroom : true; onToggled: (on) => sec.sound.autoHeadroom = on }
        }
        SoundSliderRow {
            label: qsTr("Peak ceiling")
            hint: qsTr("A safety limiter after everything else keeps the output under this level, inter-sample peaks included. Lower is safer for older DACs and Bluetooth.")
            from: -6; to: -0.1; decimals: 1; suffix: " dBTP"
            value: sec.sound ? sec.sound.levelCeiling : -1
            onEdited: (v) => sec.sound.levelCeiling = Math.round(v * 10) / 10
        }
    }
}
