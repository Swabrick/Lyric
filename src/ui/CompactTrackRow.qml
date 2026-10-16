import QtQuick

// A small song row for the right-hand panels: artwork, title, artist, length.
Rectangle {
    id: row

    property url cover: ""
    property string title: ""
    property string subtitle: ""
    property string trailing: ""
    property int number: 0          // shows a rank number before the artwork when > 0
    property bool showChevron: false
    signal clicked()

    height: 48
    radius: 10
    color: hover.hovered ? Qt.rgba(1, 1, 1, 0.06) : "transparent"
    Behavior on color { ColorAnimation { duration: Theme.hoverMs } }

    Text {
        visible: row.number > 0
        x: 6
        width: 16
        anchors.verticalCenter: parent.verticalCenter
        horizontalAlignment: Text.AlignHCenter
        text: row.number
        color: Theme.textSecondary
        font.family: Theme.fontFamily
        font.pixelSize: 12
    }
    Cover {
        id: art
        x: row.number > 0 ? 30 : 4
        anchors.verticalCenter: parent.verticalCenter
        width: 36
        height: 36
        round: 14
        source: row.cover
    }
    Column {
        anchors.left: art.right
        anchors.leftMargin: 10
        anchors.right: tail.left
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        Text {
            width: parent.width
            text: row.title
            elide: Text.ElideRight
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 12
            font.weight: Font.Medium
        }
        Text {
            width: parent.width
            visible: text.length > 0
            text: row.subtitle
            elide: Text.ElideRight
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 11
        }
    }
    Row {
        id: tail
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
        Text {
            visible: text.length > 0
            text: row.trailing
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 11
            anchors.verticalCenter: parent.verticalCenter
        }
        Icon { visible: row.showChevron; name: "chevronRight"; size: 16; color: Theme.textSecondary; anchors.verticalCenter: parent.verticalCenter }
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: row.clicked() }
}
