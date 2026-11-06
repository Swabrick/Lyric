import QtQuick

// One song or video in a list (search results, an album): picture, title, who, length, and
// buttons. Pressing the row plays it; the "..." button opens the menu.
Item {
    id: root

    property string thumb: ""
    property string title: ""
    property string subtitle: ""
    property string duration: ""
    property bool playable: true
    property bool explicit: false   // carries the \"E\" tag
    property int number: 0          // shown instead of the picture when > 0 (album track numbers)
    signal hinted()   // the pointer has rested on the row: a click is likely
    signal activated()
    signal menuRequested(real x, real y)

    height: 58

    Rectangle {
        anchors.fill: parent
        anchors.leftMargin: -6
        anchors.rightMargin: -6
        radius: Theme.rowRadius
        color: hover.hovered ? Theme.navHover : "transparent"
        Behavior on color { ColorAnimation { duration: Theme.hoverMs } }
    }

    Item {
        id: art
        x: 0
        y: 5
        width: 48
        height: 48
        Cover {
            anchors.fill: parent
            visible: root.number <= 0
            round: 12
            source: App.remote(root.thumb)
        }
        Text {
            anchors.centerIn: parent
            visible: root.number > 0
            text: root.number
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 14
        }
    }

    Column {
        anchors.left: art.right
        anchors.leftMargin: 14
        anchors.right: lengthText.left
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 3
        Text {
            width: parent.width
            text: root.title
            elide: Text.ElideRight
            color: root.playable ? Theme.textPrimary : Theme.textSecondary
            font.family: Theme.fontFamily
            font.pixelSize: 14
            font.weight: Font.Medium
        }
        Text {
            width: parent.width
            text: root.subtitle
            elide: Text.ElideRight
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 12
        }
    }

    Rectangle {
        visible: root.explicit
        anchors.right: lengthText.left
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        width: 16
        height: 16
        radius: 3
        color: Theme.textTertiary
        Text { anchors.centerIn: parent; text: "E"; color: Theme.accentText; font.family: Theme.fontFamily; font.pixelSize: 10; font.weight: Font.Bold }
    }
    Text {
        id: lengthText
        anchors.right: moreButton.left
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        text: root.duration
        color: Theme.textTertiary
        font.family: Theme.fontFamily
        font.pixelSize: 12
    }

    Rectangle {
        id: moreButton
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: 30
        height: 30
        radius: 15
        color: moreHover.hovered ? Theme.pillHover : "transparent"
        opacity: hover.hovered || moreHover.hovered ? 1 : 0.5
        Icon { anchors.centerIn: parent; name: "more"; size: 18; color: Theme.textSecondary }
        HoverHandler { id: moreHover; cursorShape: Qt.PointingHandCursor }
        TapHandler {
            onTapped: {
                const p = moreButton.mapToItem(null, 0, moreButton.height)
                root.menuRequested(p.x - 190, p.y)
            }
        }
    }

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    Timer { interval: 220; running: hover.hovered; repeat: false; onTriggered: root.hinted() }
    TapHandler { onTapped: root.activated() }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (point) => {
            const p = root.mapToItem(null, point.position.x, point.position.y)
            root.menuRequested(p.x, p.y)
        }
    }
}
