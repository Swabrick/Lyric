import QtQuick

// One vertical equaliser band: drag (or click) to set the gain, double-click
// to reset it to 0 dB. The value is in dB, -12 .. +12.
Item {
    id: root

    property real value: 0
    property string label: ""
    property real range: 12
    property color fillColor: Theme.accent
    signal moved(real db)

    implicitWidth: 40
    implicitHeight: 190

    readonly property real trackTop: 8
    readonly property real trackHeight: height - 8 - 34

    function dbToY(db) { return trackTop + (1 - (db + range) / (2 * range)) * trackHeight }
    function yToDb(y) {
        const t = Math.max(0, Math.min(1, (y - trackTop) / trackHeight))
        return Math.round((1 - t) * 2 * range - range) // whole dB steps
    }

    Rectangle {
        id: rail
        x: parent.width / 2 - 2
        y: root.trackTop
        width: 4
        height: root.trackHeight
        radius: 2
        color: Qt.rgba(1, 1, 1, 0.14)
    }
    // The zero line.
    Rectangle {
        x: parent.width / 2 - 9
        y: root.dbToY(0)
        width: 18
        height: 1
        color: Qt.rgba(1, 1, 1, 0.28)
    }
    // Fill from the zero line to the handle.
    Rectangle {
        x: rail.x
        width: 4
        radius: 2
        y: Math.min(root.dbToY(0), root.dbToY(root.value))
        height: Math.abs(root.dbToY(root.value) - root.dbToY(0))
        color: root.fillColor
    }
    Rectangle {
        id: handle
        width: area.pressed || area.containsMouse ? 16 : 14
        height: width
        radius: width / 2
        x: parent.width / 2 - width / 2
        y: root.dbToY(root.value) - height / 2
        color: root.fillColor
        Behavior on width { NumberAnimation { duration: 80 } }
    }

    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height - 30
        text: (root.value > 0 ? "+" : "") + Math.round(root.value)
        color: root.value === 0 ? Theme.textTertiary : Theme.textPrimary
        font.family: Theme.fontFamily
        font.pixelSize: 11
    }
    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height - 15
        text: root.label
        color: Theme.textTertiary
        font.family: Theme.fontFamily
        font.pixelSize: 11
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onPressed: (m) => root.moved(root.yToDb(m.y))
        onPositionChanged: (m) => { if (pressed) root.moved(root.yToDb(m.y)) }
        onDoubleClicked: root.moved(0)
    }
}
