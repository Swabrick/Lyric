import QtQuick

// Speaker icon plus a short slider. Unlike the seek bar it changes the value
// live while dragging. Clicking the icon mutes / restores.
Item {
    id: root

    property real value: 1          // 0..1
    property color fillColor: Theme.accent
    signal moved(real value)

    property real _beforeMute: 0.8

    implicitWidth: 130
    implicitHeight: 24

    Item {
        id: iconButton
        width: 24
        height: parent.height

        Icon {
            anchors.centerIn: parent
            name: "volume"
            size: 18
            color: root.value <= 0 ? Theme.textTertiary : Theme.textPrimary
        }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        TapHandler {
            onTapped: {
                if (root.value > 0) {
                    root._beforeMute = root.value
                    root.moved(0)
                } else {
                    root.moved(root._beforeMute)
                }
            }
        }
    }

    Item {
        id: slider
        x: iconButton.width + 8
        width: parent.width - x
        height: parent.height

        Rectangle {
            id: track
            width: parent.width
            height: 3
            radius: 1.5
            anchors.verticalCenter: parent.verticalCenter
            color: Qt.rgba(1, 1, 1, 0.16)
        }
        Rectangle {
            id: fill
            height: 3
            radius: 1.5
            anchors.verticalCenter: parent.verticalCenter
            width: track.width * Math.max(0, Math.min(1, root.value))
            color: root.fillColor
        }
        Rectangle {
            width: 9
            height: 9
            radius: 4.5
            anchors.verticalCenter: parent.verticalCenter
            x: fill.width - width / 2
            color: root.fillColor
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            function update(x) { root.moved(Math.max(0, Math.min(1, x / track.width))) }
            onPressed: (mouse) => update(mouse.x)
            onPositionChanged: (mouse) => { if (pressed) update(mouse.x) }
        }
    }
}
