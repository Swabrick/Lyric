import QtQuick

// A row of artists: a round picture, the name and how many songs there are, with arrows that scroll the row.
Item {
    id: root

    property string title: ""
    property var artists: []     // [{ name, thumb, count }]
    signal artistClicked(string name)

    height: header.height + 6 + 170

    ShelfHeader {
        id: header
        width: parent.width
        title: root.title
        canPrevious: !list.atXBeginning
        canNext: !list.atXEnd
        onPreviousClicked: scrollBy(-list.width * 0.8)
        onNextClicked: scrollBy(list.width * 0.8)
    }

    NumberAnimation { id: scroller; target: list; property: "contentX"; duration: 280; easing.type: Easing.OutCubic }
    function scrollBy(dx) {
        scroller.stop()
        scroller.from = list.contentX
        scroller.to = Math.max(0, Math.min(list.contentWidth - list.width, list.contentX + dx))
        scroller.start()
    }

    ListView {
        id: list
        y: header.height + 6
        width: parent.width
        height: 170
        orientation: ListView.Horizontal
        spacing: 22
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: root.artists
        delegate: Item {
            id: cell
            required property var modelData
            width: 112
            height: list.height

            Cover {
                id: face
                width: 112
                height: 112
                round: 50
                icon: "person"
                source: App.remote(cell.modelData.thumb)
                scale: hover.hovered ? 1.03 : 1
                Behavior on scale { NumberAnimation { duration: 140 } }
            }
            Text {
                y: face.height + 8
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: cell.modelData.name
                elide: Text.ElideRight
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 13
                font.weight: Font.Medium
            }
            Text {
                y: face.height + 26
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: cell.modelData.count === 1 ? qsTr("1 song") : qsTr("%1 songs").arg(cell.modelData.count)
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }
            HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.artistClicked(cell.modelData.name) }
        }
    }
}
