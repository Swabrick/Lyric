import QtQuick
import QtQuick.Effects

// A softly blurred, darkened copy of the artwork, used as a page backdrop.
// Only built with Qt 6.5+ (MultiEffect); older Qt keeps the plain colour glow.
Item {
    id: root

    property url source
    property real blurAmount: 1.0
    property real dim: 0.55

    Image {
        id: picture
        anchors.fill: parent
        source: root.source
        sourceSize: Qt.size(160, 160)   // tiny on purpose: it is blurred anyway
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        cache: false
        visible: false
    }
    MultiEffect {
        anchors.fill: parent
        source: picture
        autoPaddingEnabled: false
        blurEnabled: true
        blurMax: 64
        blur: root.blurAmount
        brightness: -root.dim
        saturation: 0.25
    }
}
