import QtQuick

// An opened album, artist, playlist or "Liked Songs": artwork, title, Play /
// Shuffle, and the songs. (Fills its parent; the page shows it instead of its list.)
Item {
    id: root

    property var library
    property var player
    // What the search box holds: narrows the songs shown here.
    property string query: ""
    readonly property string kind: library ? library.detailKind : ""
    readonly property bool isPlaylist: kind === "playlist"
    signal backRequested()

    property bool confirmDelete: false
    onKindChanged: confirmDelete = false

    Binding {
        target: root.library ? root.library.detailTracks : null
        property: "filterText"
        value: root.query
        when: root.visible
        restoreMode: Binding.RestoreNone
    }

    Rectangle {
        id: back
        width: 34
        height: 34
        radius: 17
        color: backHover.hovered ? Theme.pillHover : Theme.pill
        Icon { anchors.centerIn: parent; name: "arrowLeft"; size: 18; color: Theme.textPrimary }
        HoverHandler { id: backHover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: root.backRequested() }
    }

    Row {
        id: head
        y: 50
        spacing: 22
        height: 140

        Cover {
            width: 140
            height: 140
            round: root.kind === "artist" ? 50 : 6
            icon: root.kind === "liked" ? "heart" : (root.kind === "artist" ? "person" : (root.kind === "folder" ? "folder" : "note"))
            tint: root.kind === "liked" ? "#6A5A52" : "#3A2F2B"
            source: root.library ? root.library.detailCover : ""
        }

        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(200, root.width - 140 - 22)
            spacing: 8

            Text {
                text: root.kind === "artist" ? qsTr("ARTIST") : (root.kind === "album" ? qsTr("ALBUM") : (root.kind === "folder" ? qsTr("FOLDER") : qsTr("PLAYLIST")))
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 11
                font.letterSpacing: 1.5
            }
            Text {
                width: parent.width
                text: root.library ? root.library.detailTitle : ""
                elide: Text.ElideRight
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 28
                font.weight: Font.Medium
            }
            Text {
                width: parent.width
                text: root.library ? root.library.detailSubtitle : ""
                elide: Text.ElideRight
                color: Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: 13
            }
            Row {
                spacing: 10
                topPadding: 6
                PillButton { text: qsTr("Play"); icon: "play"; primary: true; enabled: list.count > 0; onClicked: root.library.playDetail(false) }
                PillButton { text: qsTr("Shuffle"); icon: "shuffle"; enabled: list.count > 0; onClicked: root.library.playDetail(true) }
                PillButton {
                    visible: root.isPlaylist
                    text: root.confirmDelete ? qsTr("Click again to delete") : qsTr("Delete")
                    icon: "trash"
                    onClicked: {
                        if (root.confirmDelete) root.library.deletePlaylist(root.library.detailId)
                        else root.confirmDelete = true
                    }
                }
            }
        }
    }

    ListView {
        id: list
        y: head.y + head.height + 22
        width: parent.width
        height: parent.height - y
        clip: true
        spacing: 2
        boundsBehavior: Flickable.StopAtBounds
        model: root.library ? root.library.detailTracks : null

        delegate: TrackRow {
            required property int index
            required property var model
            width: list.width
            number: model.number
            showNumber: true
            showAlbum: root.kind !== "album"
            path: model.path
            title: model.title
            artist: model.artist
            album: model.album
            durationText: model.durationText
            cover: model.cover
            liked: model.liked
            unplayable: model.unplayable === true
            explicit: model.explicit === true
            current: root.player && root.player.currentPath === model.path
            onActivated: root.library.playModelRow(list.model, index)
        }

        Text {
            visible: list.count === 0
            anchors.centerIn: parent
            text: root.query.length > 0 ? qsTr("No songs match \u201c%1\u201d.").arg(root.query)
                  : (root.isPlaylist || root.kind === "liked" ? qsTr("No songs here yet. Use the \u2026 menu on any song to add it.") : "")
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 13
        }
    }
}
