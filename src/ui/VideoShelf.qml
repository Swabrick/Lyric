import QtQuick
import Lyric.UI

// One titled row of videos on the For you screen: scrolls sideways by hand (the arrows, the wheel over it, or a
// drag; it never moves by itself), and "Show all" opens the same videos as a grid.
Item {
    id: root

    property string title: ""
    property var items: []
    property bool continueRow: false       // videos with a progress bar (and no channel picture)
    property bool expanded: false
    readonly property real cardWidth: width >= 1000 ? 278 : 250
    readonly property real gap: 20

    signal activated(var item)
    signal hinted(var item)
    signal menuRequested(var item, real x, real y)

    height: header.height + 10 + (expanded ? grid.height : strip.height)

    Item {
        id: header
        width: parent.width
        height: 34
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: root.title
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSection
            font.weight: Font.Medium
        }
        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            Text {
                visible: root.items.length > 3
                anchors.verticalCenter: parent.verticalCenter
                rightPadding: 6
                text: root.expanded ? qsTr("Show less") : qsTr("Show all")
                color: allHover.hovered ? Theme.textPrimary : Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: 12
                HoverHandler { id: allHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: root.expanded = !root.expanded }
            }
            Repeater {
                model: root.expanded || root.items.length <= 3 ? [] : [{ dir: -1, icon: "back", rot: 0 }, { dir: 1, icon: "back", rot: 180 }]
                delegate: Rectangle {
                    required property var modelData
                    width: 30; height: 30; radius: 15
                    color: arrowHover.hovered ? Theme.pillHover : Theme.pill
                    opacity: modelData.dir < 0 ? (strip.contentX > 4 ? 1 : 0.35) : (strip.contentX < strip.contentWidth - strip.width - 4 ? 1 : 0.35)
                    Icon { anchors.centerIn: parent; name: modelData.icon; size: 16; color: Theme.textPrimary; rotation: modelData.rot }
                    HoverHandler { id: arrowHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: strip.scrollBy(modelData.dir) }
                }
            }
        }
    }

    // collapsed: one row
    ListView {
        id: strip
        visible: !root.expanded
        y: header.height + 10
        width: parent.width
        height: Math.round(root.cardWidth * 9 / 16) + 12 + 76
        orientation: ListView.Horizontal
        spacing: root.gap
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: root.expanded ? [] : root.items
        function scrollBy(direction) {
            const step = (root.cardWidth + root.gap) * 3 * direction
            scrollAnim.to = Math.max(0, Math.min(strip.contentWidth - strip.width, strip.contentX + step))
            scrollAnim.restart()
        }
        NumberAnimation { id: scrollAnim; target: strip; property: "contentX"; duration: 280; easing.type: Easing.OutCubic }
        delegate: VideoCard {
            required property var modelData
            width: root.cardWidth
            height: implicitHeight
            thumb: modelData.thumb || ""
            title: modelData.title || ""
            channel: modelData.subtitle || ""
            meta: root.continueRow ? (modelData.left || "") : (modelData.meta || "")
            duration: root.continueRow ? "" : (modelData.duration || "")
            avatar: root.continueRow ? "" : (modelData.avatar || "")
            showAvatar: !root.continueRow
            progress: modelData.fraction || 0
            onHinted: root.hinted(modelData)
            onClicked: root.activated(modelData)
            onMenuRequested: (x, y) => root.menuRequested(modelData, x, y)
        }
    }

    // expanded: all of it as a grid
    VideoGrid {
        id: grid
        visible: root.expanded
        y: header.height + 10
        width: parent.width
        videos: root.expanded ? root.items : []
        onActivated: (item) => root.activated(item)
        onHinted: (item) => root.hinted(item)
        onMenuRequested: (item, x, y) => root.menuRequested(item, x, y)
    }
}
