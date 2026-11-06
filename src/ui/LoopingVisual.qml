import QtQuick
import QtQuick.Shapes

// A short visual that repeats without a seam while a song plays: four soft lights in the colours of the
// cover drift round on slow loops (one lap every `period` ms, so the end joins the start exactly).
// It is drawn from the cover's palette, so every song gets its own look; a real video loop supplied by an
// artist would use the same place in the screen.
Item {
    id: root

    property var colors: ["#B9774A", "#6A4A8A", "#3A6A8A", "#8A4A5A"]
    property bool running: true
    property real period: 18000
    property real phase: 0
    property real strength: 0.5

    clip: true
    opacity: running ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 600 } }

    NumberAnimation on phase {
        from: 0
        to: 1
        duration: root.period
        loops: Animation.Infinite
        running: root.running && root.visible
    }

    Repeater {
        model: 4
        delegate: Shape {
            id: light
            required property int index
            readonly property real angle: (root.phase + light.index / 4) * Math.PI * 2
            readonly property color tone: root.colors && root.colors.length > 0 ? root.colors[light.index % root.colors.length] : "#B9774A"
            width: Math.max(root.width, root.height) * 0.9
            height: width
            x: root.width * (0.5 + 0.30 * Math.cos(light.angle + light.index * 1.3)) - width / 2
            y: root.height * (0.5 + 0.30 * Math.sin(light.angle * (light.index % 2 === 0 ? 1 : -1) + light.index * 0.9)) - height / 2
            antialiasing: false
            ShapePath {
                strokeColor: "transparent"
                fillGradient: RadialGradient {
                    centerX: light.width / 2
                    centerY: light.height / 2
                    centerRadius: light.width / 2
                    focalX: centerX
                    focalY: centerY
                    GradientStop { position: 0.0; color: Qt.rgba(light.tone.r, light.tone.g, light.tone.b, root.strength) }
                    GradientStop { position: 0.55; color: Qt.rgba(light.tone.r, light.tone.g, light.tone.b, root.strength * 0.35) }
                    GradientStop { position: 1.0; color: Qt.rgba(light.tone.r, light.tone.g, light.tone.b, 0.0) }
                }
                PathSvg { path: "M0 0 L" + light.width + " 0 L" + light.width + " " + light.height + " L0 " + light.height + " Z" }
            }
        }
    }
}
