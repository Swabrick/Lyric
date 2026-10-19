import QtQuick

// A video to carry on watching: its name, where it was left and a progress bar.
Rectangle {
    id: card

    property string title: ""
    property string subtitle: ""
    property real fraction: 0
    property real position: 0
    property real duration: 0
    signal clicked()

    width: 250
    height: 92
    radius: Theme.rowRadius
    color: hover.hovered ? Theme.pillHover : Theme.pill
    Behavior on color { ColorAnimation { duration: Theme.hoverMs } }

    Icon {
        x: 14
        y: 14
        name: "play"
        size: 18
        color: Theme.accentBright
    }
    Column {
        x: 42
        y: 12
        width: parent.width - 56
        spacing: 3
        Text {
            width: parent.width
            text: card.title
            elide: Text.ElideRight
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
        }
        Text {
            width: parent.width
            visible: text.length > 0
            text: card.subtitle
            elide: Text.ElideRight
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 11
        }
    }
    Text {
        x: 14
        anchors.bottom: bar.top
        anchors.bottomMargin: 6
        text: card.duration > 0
              ? qsTr("%1 left").arg(Format.time(Math.max(0, card.duration - card.position)))
              : qsTr("Resume at %1").arg(Format.time(card.position))
        color: Theme.textSecondary
        font.family: Theme.fontFamily
        font.pixelSize: 11
    }
    Rectangle {
        id: bar
        x: 14
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 12
        width: parent.width - 28
        height: 3
        radius: 1.5
        color: Qt.rgba(1, 1, 1, 0.14)
        Rectangle {
            width: parent.width * Math.min(1, card.fraction)
            height: parent.height
            radius: 1.5
            color: Theme.accentBright
        }
    }

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: card.clicked() }
}
