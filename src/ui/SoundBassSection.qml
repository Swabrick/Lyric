import QtQuick
import Lyric.UI

// Sound > Bass Studio: a safe, tuneable bass enhancer. It never exceeds its validated boost limits, makes headroom
// for itself, and can be compared with the original at a matched loudness.
Column {
    id: sec
    property var sound
    width: parent ? parent.width : 600
    spacing: 14

    readonly property bool on: sound ? sound.bassEnabled : false
    function summaryOf(id) {
        const list = sound ? sound.bassCharacters : []
        for (const c of list) if (c.id === id) return c.summary
        return ""
    }

    SettingsSection {
        title: qsTr("Bass Studio")
        subtitle: qsTr("Shapes the low end with smooth filters, not a distorted bass boost. Every character has a boost limit, the level before it is lowered to make room, and a subsonic filter keeps inaudible rumble out of your speakers.")

        SettingsRow {
            label: qsTr("Bass enhancement")
            hint: sec.on ? qsTr("On. Changes glide in, so you can tune it while a song plays.") : qsTr("Off. The sound is left exactly as it is.")
            ToggleSwitch { checked: sec.on; onToggled: (on) => sec.sound.bassEnabled = on }
        }

        Flow {
            width: parent.width
            spacing: 6
            opacity: sec.on ? 1 : 0.45
            Repeater {
                model: sec.sound ? sec.sound.bassCharacters : []
                delegate: Chip {
                    required property var modelData
                    text: modelData.name
                    selected: sec.sound.bassCharacter === modelData.id
                    onClicked: { sec.sound.bassCharacter = modelData.id; if (!sec.on) sec.sound.bassEnabled = true }
                }
            }
        }
        Text {
            width: parent.width
            text: sec.summaryOf(sec.sound ? sec.sound.bassCharacter : "")
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 12
        }

        BassCurveView {
            width: parent.width
            sound: sec.sound
            opacity: sec.on ? 1 : 0.5
        }
        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            visible: sec.on
            text: sec.sound && sec.sound.bassMaxBoostDb > 0.05
                  ? qsTr("Lifts the low end by up to +%1 dB. The level is lowered first so the boost has room.").arg(sec.sound.bassMaxBoostDb.toFixed(1))
                  : qsTr("Flat: nothing is being added right now.")
            color: Theme.textSecondary
            font.family: Theme.fontFamily
            font.pixelSize: 12
        }
    }

    SettingsSection {
        title: qsTr("Tune it")
        opacity: sec.on ? 1 : 0.5
        enabled: sec.on

        SoundSliderRow {
            label: qsTr("Intensity")
            hint: qsTr("How much of the character is applied.")
            displayScale: 100; suffix: "%"
            value: sec.sound ? sec.sound.bassIntensity : 0.5
            onEdited: (v) => sec.sound.bassIntensity = v
        }
        SoundSliderRow {
            label: qsTr("Focus")
            hint: qsTr("Moves the emphasis lower or higher, within safe limits.")
            from: -1; to: 1; displayScale: 100; showSign: true; suffix: ""; zeroText: qsTr("Centre")
            value: sec.sound ? sec.sound.bassFocus : 0
            onEdited: (v) => sec.sound.bassFocus = Math.round(v * 20) / 20
        }
        SoundSliderRow {
            label: qsTr("Punch")
            hint: qsTr("More kick and attack; the muddy low-mids are eased back as it grows.")
            displayScale: 100; suffix: "%"
            value: sec.sound ? sec.sound.bassPunch : 0
            onEdited: (v) => sec.sound.bassPunch = v
        }
        SoundSliderRow {
            label: qsTr("Deep bass")
            hint: qsTr("More weight in the lower bass.")
            displayScale: 100; suffix: "%"
            value: sec.sound ? sec.sound.bassDeep : 0
            onEdited: (v) => sec.sound.bassDeep = v
        }
        SoundSliderRow {
            label: qsTr("Sub bass")
            hint: qsTr("The deepest audible bass. Works best on speakers and headphones that reach it.")
            displayScale: 100; suffix: "%"
            value: sec.sound ? sec.sound.bassSub : 0
            onEdited: (v) => sec.sound.bassSub = v
        }
        SettingsRow {
            label: qsTr("Subsonic protection")
            hint: qsTr("A filter below the range you can hear, whenever the low end is boosted. Saves speaker excursion and headroom.")
            ToggleSwitch { checked: sec.sound ? sec.sound.bassSubsonic : true; onToggled: (on) => sec.sound.bassSubsonic = on }
        }
    }

    SettingsSection {
        title: qsTr("Compare")
        SettingsRow {
            label: qsTr("Hear the difference")
            hint: qsTr("Switch between your bass settings and the original. The original is matched to about the same loudness, so the louder one does not just sound better.")
            enabled: sec.on
            opacity: enabled ? 1 : 0.45
            SegmentedControl {
                options: [{ value: "on", text: qsTr("With bass") }, { value: "off", text: qsTr("Original") }]
                current: sec.sound && sec.sound.bassCompareOff ? "off" : "on"
                onPicked: (v) => sec.sound.bassCompareOff = (v === "off")
            }
        }
        SettingsRow {
            label: qsTr("Start over")
            hint: qsTr("Back to the default settings for Bass Studio.")
            PillButton { text: qsTr("Reset"); onClicked: sec.sound.resetBass() }
        }
    }
}
