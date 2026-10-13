import QtQuick

// The progress line: shows how far through the track we are, and seeks when
// clicked or dragged. While dragging it shows the drag position, and only asks
// the engine to seek when the mouse is released.
Item {
    id: root

    property real value: 0       // current position, seconds
    property real maximum: 0     // track length, seconds (0 = unknown)
    property color fillColor: Theme.accent
    property bool seekable: maximum > 0
    signal seekRequested(real seconds)

    readonly property bool dragging: area.pressed
    readonly property real shown: dragging ? dragValue : value
    property real dragValue: 0

    implicitHeight: 16

    function positionToSeconds(x) {
        return Math.max(0, Math.min(1, x / track.width)) * root.maximum
    }

    Rectangle {
        id: track
        width: parent.width
        height: 4
        radius: 2
        anchors.verticalCenter: parent.verticalCenter
        color: Qt.rgba(1, 1, 1, 0.16)
    }

    Rectangle {
        id: fill
        height: 4
        radius: 2
        anchors.verticalCenter: parent.verticalCenter
        width: root.maximum > 0 ? track.width * Math.max(0, Math.min(1, root.shown / root.maximum)) : 0
        color: root.fillColor
    }

    Rectangle {
        width: area.containsMouse || root.dragging ? 12 : 10
        height: width
        radius: width / 2
        color: root.fillColor
        anchors.verticalCenter: parent.verticalCenter
        x: fill.width - width / 2
        visible: root.maximum > 0
        Behavior on width { NumberAnimation { duration: 90 } }
    }

    MouseArea {
        id: area
        anchors.fill: parent
        enabled: root.seekable
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onPressed: (mouse) => root.dragValue = root.positionToSeconds(mouse.x)
        onPositionChanged: (mouse) => { if (pressed) root.dragValue = root.positionToSeconds(mouse.x) }
        onReleased: root.seekRequested(root.dragValue)
    }
}
