import QtQuick

// A square-ish artwork card with a title and subtitle. A round play button
// appears over the artwork on hover.
Item {
    id: root

    signal hinted()   // the pointer has rested on the card: a click is likely

    property url cover: ""
    property string title: ""
    property string subtitle: ""
    property string icon: "note"
    property int round: 10
    property real artHeight: 132
    signal clicked()
    signal playClicked()

    implicitWidth: 128
    implicitHeight: artHeight + 54

    Cover {
        id: art
        width: parent.width
        height: root.artHeight
        round: root.round
        icon: root.icon
        source: root.cover
        scale: hover.hovered ? 1.025 : 1
        Behavior on scale { NumberAnimation { duration: 140 } }
    }

    Rectangle {
        width: 36
        height: 36
        radius: 18
        x: art.width - width - 8
        y: art.height - height - 8
        color: playHover.hovered ? Theme.accentBright : Theme.accent
        opacity: hover.hovered ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 140 } }
        Icon { anchors.centerIn: parent; anchors.horizontalCenterOffset: 1; name: "play"; filled: true; size: 16; color: Theme.accentText }
        HoverHandler { id: playHover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: root.playClicked() }
    }

    Column {
        y: art.height + 10
        width: parent.width
        spacing: 3
        Text {
            width: parent.width
            text: root.title
            elide: Text.ElideRight
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 13
            font.weight: Font.DemiBold
        }
        Text {
            width: parent.width
            visible: text.length > 0
            text: root.subtitle
            elide: Text.ElideRight
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 11
            font.weight: Font.Medium
        }
    }

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    Timer { interval: 220; running: hover.hovered; repeat: false; onTriggered: root.hinted() }
    TapHandler { onTapped: root.clicked() }
}
