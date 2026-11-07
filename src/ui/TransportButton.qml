import QtQuick

// A round icon button for the player controls. `big` is the large play/pause
// button, drawn as a filled disc.
Item {
    id: root

    property string icon: ""
    property real size: 40
    property real iconSize: 22
    property bool big: false
    property bool filledIcon: false
    property color color: Theme.textPrimary
    property color discColor: "#594F49"
    property bool ring: false       // `big` drawn as a dark disc with a light ring (the player screen)
    property bool active: false     // e.g. shuffle switched on
    signal clicked()

    width: size
    height: size
    opacity: enabled ? 1 : 0.38

    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: root.big ? root.discColor : Qt.rgba(1, 1, 1, hover.hovered ? 0.1 : 0)
        border.width: root.big && root.ring ? 2 : 0
        border.color: Theme.textPrimary
        scale: root.big && hover.hovered ? 1.05 : 1
        Behavior on color { ColorAnimation { duration: Theme.hoverMs } }
        Behavior on scale { NumberAnimation { duration: Theme.hoverMs } }
    }

    Icon {
        anchors.centerIn: parent
        name: root.icon
        size: root.iconSize
        filled: root.filledIcon
        color: root.active ? Theme.accentBright : root.color
        strokeWidth: 1.8
    }

    HoverHandler {
        id: hover
        enabled: root.enabled
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        enabled: root.enabled
        onTapped: root.clicked()
    }
}
