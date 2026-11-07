import QtQuick

// Placeholder rows (a picture and two lines of text each) shown while a search is on its way.
Column {
    id: root

    property int rows: 6
    property int rowHeight: 60
    property int artSize: 44
    property bool running: visible

    spacing: 0

    property real phase: 0
    NumberAnimation on phase {
        from: 0
        to: 1
        duration: 1300
        loops: Animation.Infinite
        running: root.running
    }

    Repeater {
        model: root.rows
        delegate: Item {
            required property int index
            width: root.width
            height: root.rowHeight

            ShimmerBlock {
                id: art
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                width: root.artSize
                height: root.artSize
                radius: 8
                phase: root.phase
            }
            ShimmerBlock {
                x: art.x + art.width + 14
                y: parent.height / 2 - 14
                width: (parent.width - x - 40) * (0.78 - (index % 3) * 0.14)
                height: 11
                radius: 5.5
                phase: root.phase
            }
            ShimmerBlock {
                x: art.x + art.width + 14
                y: parent.height / 2 + 5
                width: (parent.width - x - 40) * (0.46 - (index % 2) * 0.08)
                height: 9
                radius: 4.5
                phase: root.phase
            }
        }
    }
}
