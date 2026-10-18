import QtQuick

// The shuffle and repeat buttons. repeat cycles off -> all -> one; "one" shows a small 1.
Item {
    id: root

    property var player
    property string kind: "shuffle"      // "shuffle" | "repeat"
    property real size: 40
    property real iconSize: 22

    readonly property bool isShuffle: kind === "shuffle"
    readonly property bool on: player ? (isShuffle ? player.shuffle : player.repeat !== "off") : false

    width: size
    height: size

    TransportButton {
        anchors.fill: parent
        size: root.size
        iconSize: root.iconSize
        icon: root.kind
        active: root.on
        enabled: root.player !== null && root.player !== undefined
        onClicked: {
            if (root.isShuffle)
                root.player.shuffle = !root.player.shuffle
            else
                root.player.repeat = root.player.repeat === "off" ? "all" : (root.player.repeat === "all" ? "one" : "off")
        }
    }
    // The tiny "1" badge for repeat-one.
    Rectangle {
        visible: !root.isShuffle && root.player && root.player.repeat === "one"
        width: 12
        height: 12
        radius: 6
        x: root.width * 0.62
        y: root.height * 0.18
        color: Theme.accentBright
        Text {
            anchors.centerIn: parent
            text: "1"
            color: Theme.accentText
            font.family: Theme.fontFamily
            font.pixelSize: 9
            font.weight: Font.Bold
        }
    }
}
