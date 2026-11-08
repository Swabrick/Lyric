import QtQuick

// A grey placeholder shape with a soft highlight sweeping across it: the "loading" look. Every block
// follows the shared ShimmerClock, so all the placeholders on the screen sweep together.
Rectangle {
    id: root

    readonly property real phase: ShimmerClock.phase

    color: Qt.rgba(1, 1, 1, 0.075)
    clip: true

    // The clock runs only while a block is shown.
    property bool counted: false
    function syncClock() {
        if (visible && !counted) { counted = true; ShimmerClock.users += 1 }
        else if (!visible && counted) { counted = false; ShimmerClock.users -= 1 }
    }
    onVisibleChanged: syncClock()
    Component.onCompleted: syncClock()
    Component.onDestruction: if (counted) ShimmerClock.users -= 1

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
