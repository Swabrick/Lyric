import QtQuick
import Lyric.UI

// A settings row with a slider and a live value: label and hint on the left, "slider  value" on the right.
SettingsRow {
    id: row
    property real from: 0
    property real to: 1
    property real value: 0
    property int decimals: 0
    property real displayScale: 1       // the number shown is value * displayScale (e.g. 100 for percent)
    property string suffix: ""
    property bool showSign: false
    property string zeroText: ""        // shown instead of the number when the value is 0
    signal edited(real value)

    Row {
        spacing: 10
        Slider01 {
            width: 170
            value: row.to > row.from ? Math.max(0, Math.min(1, (row.value - row.from) / (row.to - row.from))) : 0
            onMoved: (v) => row.edited(row.from + v * (row.to - row.from))
        }
        Text {
            width: 72
            anchors.verticalCenter: parent.verticalCenter
            horizontalAlignment: Text.AlignRight
            text: {
                const shown = row.value * row.displayScale
                if (row.zeroText.length > 0 && Math.abs(shown) < 0.5 * Math.pow(10, -row.decimals)) return row.zeroText
                return (row.showSign && shown > 0 ? "+" : "") + shown.toFixed(row.decimals) + row.suffix
            }
            color: Theme.textSecondary
            font.family: Theme.fontFamily
            font.pixelSize: 12
        }
    }
}
