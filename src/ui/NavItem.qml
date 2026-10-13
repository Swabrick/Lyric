import QtQuick

// One row of the sidebar: icon + label. The active row gets a lighter fill
// and the accent bar on its left edge.
Rectangle {
    id: root

    property string icon: ""
    property string text: ""
    property bool active: false
    signal clicked()

    width: Theme.navItemWidth
    height: Theme.navItemHeight
    radius: Theme.rowRadius
    color: active ? Theme.navActive : (hover.hovered ? Theme.navHover : "transparent")

    Behavior on color { ColorAnimation { duration: Theme.hoverMs } }

    // Accent bar on the left edge of the active row.
    Rectangle {
        width: 3
        height: 26
        radius: 1.5
        anchors.verticalCenter: parent.verticalCenter
        color: Theme.accentBright
        opacity: root.active ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.hoverMs } }
    }

    Icon {
        x: 22 - size / 2 + 11
        anchors.verticalCenter: parent.verticalCenter
        name: root.icon
        size: 26
        strokeWidth: 1.8
        color: Theme.accent
    }

    Text {
        x: 57
        anchors.verticalCenter: parent.verticalCenter
        text: root.text
        color: Theme.textPrimary
        font.family: Theme.fontFamily
        font.pixelSize: Math.round(Theme.fontBody - 0.5)
        font.weight: Font.Medium
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler { onTapped: root.clicked() }
}
