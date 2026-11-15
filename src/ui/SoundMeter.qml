import QtQuick
import Lyric.UI

// A thin horizontal meter: a fill from `from` to `value` along a track, with an optional mark (a ceiling or target).
Item {
    id: meter
    property real from: 0
    property real to: 1
    property real value: 0
    property real mark: NaN
    property color fillColor: Theme.accent
    property string label: ""
    property string valueText: ""
    implicitHeight: 38
    implicitWidth: 300

    Text {
        x: 0; y: 0
        text: meter.label
        color: Theme.textSecondary
        font.family: Theme.fontFamily
        font.pixelSize: 12
    }
    Text {
        anchors.right: parent.right
        y: 0
        text: meter.valueText
        color: Theme.textPrimary
        font.family: Theme.fontFamily
        font.pixelSize: 12
    }
    Rectangle {
        id: track
        x: 0; y: 22
        width: parent.width; height: 6; radius: 3
        color: Theme.pill
        Rectangle {
            height: parent.height; radius: 3
            width: Math.max(0, Math.min(1, (meter.value - meter.from) / (meter.to - meter.from))) * parent.width
            color: meter.fillColor
            Behavior on width { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
        }
        Rectangle {
            visible: !isNaN(meter.mark)
            x: Math.max(0, Math.min(1, (meter.mark - meter.from) / (meter.to - meter.from))) * parent.width - 1
            y: -3; width: 2; height: 12; radius: 1
            color: Theme.textPrimary
            opacity: 0.8
        }
    }
}
