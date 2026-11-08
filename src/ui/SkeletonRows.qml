import QtQuick

// Placeholder rows (a picture and two lines of text each) shown while a search is on its way.
Column {
    id: root

    property int rows: 6
    property int rowHeight: 60
    property int artSize: 44
    property bool running: visible   // (kept for callers; the shared clock runs while any block is shown)

    spacing: 0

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
            }
            ShimmerBlock {
                x: art.x + art.width + 14
                y: parent.height / 2 - 14
                width: (parent.width - x - 40) * (0.78 - (index % 3) * 0.14)
                height: 11
                radius: 5.5
            }
            ShimmerBlock {
                x: art.x + art.width + 14
                y: parent.height / 2 + 5
                width: (parent.width - x - 40) * (0.46 - (index % 2) * 0.08)
                height: 9
                radius: 4.5
            }
        }
    }
}
