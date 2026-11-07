import QtQuick

// A grey placeholder shape with a soft highlight sweeping across it: the "loading" look.
// `phase` (0..1) is shared by every block of one skeleton so they sweep together.
Rectangle {
    id: root

    property real phase: 0

    color: Qt.rgba(1, 1, 1, 0.075)
    clip: true

    Rectangle {
        width: parent.width * 0.7
        height: parent.height
        x: -width + (parent.width + width) * root.phase
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0) }
            GradientStop { position: 0.5; color: Qt.rgba(1, 1, 1, 0.09) }
            GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, 0) }
        }
    }
}
