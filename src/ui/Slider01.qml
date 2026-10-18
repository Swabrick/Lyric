import QtQuick

// A plain horizontal slider, 0..1, that changes live while dragging.
Item {
    id: root

    property real value: 0
    property color fillColor: Theme.accent
    signal moved(real value)

    implicitWidth: 140
    implicitHeight: 24

    Rectangle {
        id: track
        width: parent.width
        height: 4
        radius: 2
        anchors.verticalCenter: parent.verticalCenter
        color: Qt.rgba(1, 1, 1, 0.16)
    }
    Rectangle {
        height: 4
        radius: 2
        anchors.verticalCenter: parent.verticalCenter
        width: track.width * Math.max(0, Math.min(1, root.value))
        color: root.fillColor
    }
    Rectangle {
        width: area.pressed || area.containsMouse ? 14 : 12
        height: width
        radius: width / 2
        color: root.fillColor
        anchors.verticalCenter: parent.verticalCenter
        x: track.width * Math.max(0, Math.min(1, root.value)) - width / 2
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onPressed: (m) => root.moved(Math.max(0, Math.min(1, m.x / width)))
        onPositionChanged: (m) => { if (pressed) root.moved(Math.max(0, Math.min(1, m.x / width))) }
    }
}
