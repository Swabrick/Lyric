import QtQuick
import Lyric.UI

// Sound > Diagnostics: what the sound path is really doing, in plain words. Live while this page is open.
Column {
    id: sec
    property var sound
    width: parent ? parent.width : 600
    spacing: 14

    readonly property var d: sound ? sound.diagnostics : ({})
    function db(v, digits) { return v === undefined ? "" : v.toFixed(digits === undefined ? 1 : digits) + " dB" }

    SettingsSection {
        title: qsTr("Signal path")
        subtitle: qsTr("Live values from the audio engine. Nothing here is saved or sent anywhere.")

        Repeater {
            model: [
                { k: qsTr("Output"), v: sec.d.routeOpen ? (sec.d.deviceName + "  \u00B7  " + sec.d.backend + (sec.d.shareMode === "unknown" ? "" : " " + sec.d.shareMode)) : qsTr("Not playing") },
                { k: qsTr("Lyric produces"), v: sec.d.engineFormat || "\u2014" },
                { k: qsTr("Device runs at"), v: sec.d.routeOpen ? (sec.d.deviceFormat + (sec.d.converting ? qsTr("  \u00B7  converted by the audio layer") : qsTr("  \u00B7  no conversion"))) : "\u2014" },
                { k: qsTr("Control to sound"), v: sec.d.latencyMs !== undefined ? qsTr("about %1 ms").arg(Math.round(sec.d.latencyMs)) + qsTr("  (queue %1 ms + device %2 ms)").arg(sec.d.queueMs).arg(Math.round(sec.d.deviceBufferMs)) : "\u2014" },
                { k: qsTr("Dropouts"), v: sec.d.deviceUnderruns !== undefined ? qsTr("%1 device, %2 engine").arg(sec.d.deviceUnderruns).arg(sec.d.engineStarvations) : "\u2014" },
                { k: qsTr("Last transition"), v: sec.d.transitionLabel && sec.d.transitionLabel.length > 0 ? sec.d.transitionLabel : "\u2014" }
            ]
            delegate: Item {
                required property var modelData
                width: sec.width
                height: 28
                Text { x: 0; width: 150; anchors.verticalCenter: parent.verticalCenter; text: modelData.k; color: Theme.textTertiary; font.family: Theme.fontFamily; font.pixelSize: 12 }
                Text { x: 160; width: parent.width - 160; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: modelData.v; color: Theme.textPrimary; font.family: Theme.fontFamily; font.pixelSize: 12 }
            }
        }
    }

    SettingsSection {
        title: qsTr("Level and safety")
        SoundMeter {
            width: parent.width
            from: -24; to: 0
            value: sec.d.outputPeakDbfs !== undefined ? sec.d.outputPeakDbfs : -24
            mark: sec.d.ceilingDb !== undefined ? sec.d.ceilingDb : -1
            label: qsTr("Output peak   (mark: ceiling)")
            valueText: sec.d.outputPeakDbfs !== undefined && sec.d.outputPeakDbfs > -100 ? sec.d.outputPeakDbfs.toFixed(1) + " dBFS" : "\u2014"
        }
        SoundMeter {
            width: parent.width
            from: 0; to: 12
            value: sec.d.limiterReductionDb !== undefined ? sec.d.limiterReductionDb : 0
            fillColor: (sec.d.limiterReductionDb || 0) > 6 ? "#E0894F" : Theme.accent
            label: qsTr("Limiter turning peaks down")
            valueText: sec.db(sec.d.limiterReductionDb || 0)
        }
        Repeater {
            model: [
                { k: qsTr("Preamp for boosts"), v: sec.db(sec.d.preampDb || 0) },
                { k: qsTr("Equalizer can add"), v: sec.d.eqBoostDb !== undefined ? "+" + sec.d.eqBoostDb.toFixed(1) + " dB" : "\u2014" },
                { k: qsTr("Bass can add"), v: sec.d.bassBoostDb !== undefined ? "+" + sec.d.bassBoostDb.toFixed(1) + " dB" : "\u2014" },
                { k: qsTr("Last-resort clip guard"), v: (sec.d.guardActivations || 0) === 0 ? qsTr("never needed") : qsTr("%1 samples caught \u2014 please report this").arg(sec.d.guardActivations) }
            ]
            delegate: Item {
                required property var modelData
                width: sec.width
                height: 26
                Text { x: 0; width: 170; anchors.verticalCenter: parent.verticalCenter; text: modelData.k; color: Theme.textTertiary; font.family: Theme.fontFamily; font.pixelSize: 12 }
                Text { x: 180; width: parent.width - 180; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: modelData.v; color: Theme.textPrimary; font.family: Theme.fontFamily; font.pixelSize: 12 }
            }
        }
    }

    SettingsSection {
        title: qsTr("Report a problem")
        SettingsRow {
            label: qsTr("Copy these details")
            hint: qsTr("Puts a plain-text summary on the clipboard to paste into a bug report. It contains no song names or personal data.")
            PillButton { text: qsTr("Copy"); onClicked: sec.sound.copyDiagnostics() }
        }
    }
}
