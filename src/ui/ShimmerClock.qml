pragma Singleton
import QtQuick

// One shared clock for every shimmering placeholder, so they all sweep together, and the animation runs only
// while at least one placeholder is on screen (an idle app does not wake up 60 times a second for nothing).
QtObject {
    id: root

    property int users: 0
    property real phase: 0

    property NumberAnimation sweep: NumberAnimation {
        target: root
        property: "phase"
        from: 0
        to: 1
        duration: 1300
        loops: Animation.Infinite
        running: root.users > 0
    }
}
