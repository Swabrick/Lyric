import QtQuick
import QtQuick.Window

// One song in a list: artwork, title/artist, album, heart, length. Click plays
// (the rest of the list follows); right-click or "..." opens the song menu.
Rectangle {
    id: row

    property string path: ""
    property string title: ""
    property string artist: ""
    property string album: ""
    property string durationText: ""
    property url cover: ""
    property bool liked: false
    property int number: 0
    property bool showNumber: false
    property bool showAlbum: true
    property string trailingNote: ""        // e.g. "12 plays" instead of the length
    property bool current: false
    property bool unplayable: false     // the file is gone: shown dimmed, a click does nothing
    property bool explicit: false       // carries an "E" tag
    signal activated()

    height: 52
    radius: 10
    opacity: unplayable ? 0.45 : 1
    color: current ? "#2A2826" : (hover.hovered ? Qt.rgba(1, 1, 1, 0.06) : "transparent")
    Behavior on color { ColorAnimation { duration: Theme.hoverMs } }

    // Number, or a play triangle while hovering.
    Item {
        id: lead
        x: 8
        width: row.showNumber ? 28 : 0
        height: parent.height
        visible: row.showNumber
        Text {
            anchors.centerIn: parent
            visible: !hover.hovered
            text: row.number
            color: row.current ? Theme.accentBright : Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 12
        }
        Icon { anchors.centerIn: parent; visible: hover.hovered; name: "play"; filled: true; size: 14; color: Theme.textPrimary }
    }

    Cover {
        id: art
        x: row.showNumber ? lead.x + lead.width + 8 : 4
        anchors.verticalCenter: parent.verticalCenter
        width: 40
        height: 40
        round: 12
        source: row.cover

        // Play triangle over the artwork on hover.
        Rectangle {
            anchors.fill: parent
            radius: 5
            visible: hover.hovered && !row.showNumber
            color: Qt.rgba(0, 0, 0, 0.45)
            Icon { anchors.centerIn: parent; name: "play"; filled: true; size: 16; color: "white" }
        }
    }

    Column {
        id: texts
        anchors.left: art.right
        anchors.leftMargin: 12
        anchors.right: right.left
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 3
        Text {
            width: parent.width
            text: row.title
            elide: Text.ElideRight
            color: row.current ? Theme.accentBright : Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
        }
        Text {
            width: parent.width
            visible: text.length > 0
            text: row.showAlbum && row.album.length > 0 && row.artist.length > 0 ? row.artist + "  \u2022  " + row.album : (row.artist.length > 0 ? row.artist : row.album)
            elide: Text.ElideRight
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 11
        }
    }

    Row {
        id: right
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 14

        Icon {
            visible: row.liked
            name: "heart"
            filled: true
            size: 14
            color: Theme.accentBright
            anchors.verticalCenter: parent.verticalCenter
        }
        Rectangle {
            visible: row.explicit
            width: 16
            height: 16
            radius: 3
            color: Theme.textTertiary
            anchors.verticalCenter: parent.verticalCenter
            Text { anchors.centerIn: parent; text: "E"; color: Theme.accentText; font.family: Theme.fontFamily; font.pixelSize: 10; font.weight: Font.Bold }
        }
        Text {
            text: row.unplayable ? qsTr("Unavailable") : (row.trailingNote.length > 0 ? row.trailingNote : row.durationText)
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 12
            anchors.verticalCenter: parent.verticalCenter
        }
        Item {
            width: 24
            height: 24
            anchors.verticalCenter: parent.verticalCenter
            opacity: hover.hovered || menuHover.hovered ? 1 : 0.0
            Icon { anchors.centerIn: parent; name: "more"; filled: true; size: 20; color: Theme.textPrimary }
            HoverHandler { id: menuHover; cursorShape: Qt.PointingHandCursor }
            TapHandler {
                onTapped: {
                    const p = row.mapToItem(null, row.width - 30, row.height)
                    App.openTrackMenu(row.path, p.x, p.y)
                }
            }
        }
    }

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { acceptedButtons: Qt.LeftButton; onTapped: if (!row.unplayable) row.activated() }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (point) => {
            const p = row.mapToItem(null, point.position.x, point.position.y)
            App.openTrackMenu(row.path, p.x, p.y)
        }
    }
}
