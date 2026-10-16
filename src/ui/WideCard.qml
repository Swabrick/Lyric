import QtQuick

// "Made for you" card: artwork filling the card, a dark fade at the bottom with
// the title and subtitle, and a play button.
Item {
    id: root

    property url cover: ""
    property string title: ""
    property string subtitle: ""
    signal clicked()

    implicitWidth: 154
    implicitHeight: 162

    Cover {
        anchors.fill: parent
        round: 8
        tint: "#4B3A33"
        source: root.cover
    }
    Rectangle {
        anchors.fill: parent
        radius: 12
        gradient: Gradient {
            GradientStop { position: 0.35; color: "transparent" }
            GradientStop { position: 1.0; color: Qt.rgba(0, 0, 0, 0.78) }
        }
    }
    Column {
        anchors.left: parent.left
        anchors.leftMargin: 14
        anchors.right: playButton.left
        anchors.rightMargin: 6
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14
        spacing: 3
        Text {
            width: parent.width
            text: root.title
            elide: Text.ElideRight
            color: "white"
            font.family: Theme.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
        }
        Text {
            width: parent.width
            text: root.subtitle
            elide: Text.ElideRight
            color: Qt.rgba(1, 1, 1, 0.7)
            font.family: Theme.fontFamily
            font.pixelSize: 11
        }
    }
    Rectangle {
        id: playButton
        width: 30
        height: 30
        radius: 15
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 12
        color: hover.hovered ? Theme.accent : Qt.rgba(0, 0, 0, 0.55)
        Behavior on color { ColorAnimation { duration: Theme.hoverMs } }
        Icon {
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: 1
            name: "play"
            filled: true
            size: 13
            color: hover.hovered ? Theme.accentText : "white"
        }
    }
    scale: hover.hovered ? 1.02 : 1
    Behavior on scale { NumberAnimation { duration: 140 } }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: root.clicked() }
}
