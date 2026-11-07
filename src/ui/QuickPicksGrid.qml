import QtQuick

// "Quick picks": songs in compact rows, four down and three across, filled column by column, with a
// small picture, the title, and who / how many plays. When there are more songs than fit, the arrows
// move on to the next set of twelve.
Item {
    id: root

    property string title: ""
    property string kicker: ""
    property var items: []
    readonly property int pageSize: 12
    property int page: 0
    readonly property int pages: Math.max(1, Math.ceil(items.length / pageSize))
    readonly property var shown: items.slice(page * pageSize, page * pageSize + pageSize)

    signal activated(var item)
    signal hinted(var item)
    signal menuRequested(var item, real x, real y)
    signal playAllClicked()

    height: header.height + 8 + 4 * 52

    onItemsChanged: page = 0

    ShelfHeader {
        id: header
        width: parent.width
        title: root.title
        kicker: root.kicker
        actionText: qsTr("Play all")
        canPrevious: root.page > 0
        canNext: root.page < root.pages - 1
        onActionClicked: root.playAllClicked()
        onPreviousClicked: root.page = Math.max(0, root.page - 1)
        onNextClicked: root.page = Math.min(root.pages - 1, root.page + 1)
    }

    Grid {
        id: grid
        y: header.height + 8
        width: parent.width
        rows: 4
        flow: Grid.TopToBottom
        columnSpacing: 20
        rowSpacing: 0
        readonly property real cellWidth: (width - 2 * columnSpacing) / 3

        Repeater {
            model: root.shown
            delegate: Item {
                id: cell
                required property var modelData
                width: grid.cellWidth
                height: 52

                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 2
                    anchors.bottomMargin: 2
                    anchors.leftMargin: -6
                    anchors.rightMargin: -6
                    radius: Theme.rowRadius
                    color: hover.hovered ? Theme.navHover : "transparent"
                    Behavior on color { ColorAnimation { duration: Theme.hoverMs } }
                }
                Cover {
                    id: art
                    anchors.verticalCenter: parent.verticalCenter
                    width: 40
                    height: 40
                    round: 12
                    source: App.remote(cell.modelData.thumb)
                }
                Column {
                    anchors.left: art.right
                    anchors.leftMargin: 12
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Row {
                        width: parent.width
                        spacing: 6
                        Text {
                            width: Math.min(implicitWidth, parent.width - (badge.visible ? badge.width + 6 : 0))
                            text: cell.modelData.title
                            elide: Text.ElideRight
                            color: Theme.textPrimary
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                        }
                        Rectangle {
                            id: badge
                            visible: cell.modelData.explicit === true
                            anchors.verticalCenter: parent.verticalCenter
                            width: 14
                            height: 14
                            radius: 3
                            color: Theme.textTertiary
                            Text { anchors.centerIn: parent; text: "E"; color: Theme.accentText; font.family: Theme.fontFamily; font.pixelSize: 9; font.weight: Font.Bold }
                        }
                    }
                    Text {
                        width: parent.width
                        text: cell.modelData.subtitle
                        elide: Text.ElideRight
                        color: Theme.textTertiary
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                    }
                }
                HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
                Timer { interval: 220; running: hover.hovered; repeat: false; onTriggered: root.hinted(cell.modelData) }
                TapHandler { onTapped: root.activated(cell.modelData) }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: (point) => {
                        const p = cell.mapToItem(null, point.position.x, point.position.y)
                        root.menuRequested(cell.modelData, p.x, p.y)
                    }
                }
            }
        }
    }
}
