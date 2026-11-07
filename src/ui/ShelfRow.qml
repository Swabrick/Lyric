import QtQuick

// A titled row of cards (albums, mixes, songs of a genre ...) that scrolls sideways, with round arrows.
Item {
    id: root

    property string title: ""
    property string kicker: ""
    property var items: []
    property bool wide: false          // 16:9 pictures (online videos) instead of squares
    readonly property real cardWidth: wide ? 232 : 160
    readonly property real artHeight: wide ? 130 : 160

    signal activated(var item)
    signal hinted(var item)
    signal menuRequested(var item, real x, real y)

    height: header.height + 8 + artHeight + 56

    ShelfHeader {
        id: header
        width: parent.width
        title: root.title
        kicker: root.kicker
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
        y: header.height + 8
        width: parent.width
        height: root.artHeight + 56
        orientation: ListView.Horizontal
        spacing: 16
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: root.items
        delegate: MediaCard {
            id: card
            required property var modelData
            width: root.cardWidth
            artHeight: root.artHeight
            title: modelData.title
            subtitle: modelData.subtitle
            cover: App.remote(modelData.thumb)
            onHinted: root.hinted(modelData)
            onClicked: root.activated(modelData)
            onPlayClicked: root.activated(modelData)
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: (point) => {
                    const p = card.mapToItem(null, point.position.x, point.position.y)
                    root.menuRequested(card.modelData, p.x, p.y)
                }
            }
        }
    }
}
