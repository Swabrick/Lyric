import QtQuick

// A filter pill ("Playlists", "Albums", ...). The selected one is filled with the accent.
Rectangle {
    id: root

    property string text: ""
    property bool selected: false
    signal clicked()

    implicitWidth: label.implicitWidth + 28
    implicitHeight: 30
    radius: height / 2
    color: selected ? Theme.accent : (hover.hovered ? Theme.pillHover : Theme.pill)

    Behavior on color { ColorAnimation { duration: Theme.hoverMs } }

    Text {
        id: label
        anchors.centerIn: parent
        text: root.text
        color: root.selected ? Theme.accentText : Theme.textPrimary
        font.family: Theme.fontFamily
        font.pixelSize: Math.round(Theme.fontSmall)
        font.weight: Font.Medium
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler { onTapped: root.clicked() }
}
