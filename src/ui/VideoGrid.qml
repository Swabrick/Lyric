import QtQuick

// The "For you" grid: equal 16:9 video cards in three or four columns, going down the page.
Item {
    id: root

    property var videos: []
    property int topPadding: 0
    readonly property int gap: 22
    readonly property int columns: width >= 1000 ? 4 : (width >= 640 ? 3 : 2)
    readonly property real cardWidth: Math.floor((width - (columns - 1) * gap) / columns)

    signal activated(var item)
    signal hinted(var item)
    signal menuRequested(var item, real x, real y)

    height: topPadding + flow.height

    Flow {
        id: flow
        y: root.topPadding
        width: parent.width
        spacing: root.gap
        Repeater {
            model: root.videos
            delegate: VideoCard {
                id: card
                required property var modelData
                width: root.cardWidth
                height: implicitHeight
                // Every card takes the same space so the rows line up, whatever the title length.
                thumb: modelData.thumb
                title: modelData.title
                channel: modelData.subtitle
                meta: modelData.meta || ""
                duration: modelData.duration
                avatar: modelData.avatar || ""
                onHinted: root.hinted(modelData)
                onClicked: root.activated(modelData)
                onMenuRequested: (x, y) => root.menuRequested(modelData, x, y)
            }
        }
    }
}
