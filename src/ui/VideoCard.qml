import QtQuick

// One video in the "For you" grid, laid out like YouTube's home page: a 16:9 picture with the length in
// its corner, and under it the channel's round picture, the title (two lines), the channel, and views and age.
Item {
    id: root

    property string thumb: ""
    property string title: ""
    property string channel: ""
    property string meta: ""
    property string duration: ""
    property string avatar: ""
    property real progress: 0          // 0..1: how much has been watched (a thin bar along the picture's foot)
    property bool showAvatar: true     // the channel's round picture beside the title
    signal clicked()
    signal hinted()
    signal menuRequested(real x, real y)

    readonly property real artHeight: Math.round(width * 9 / 16)
    implicitHeight: artHeight + 12 + 76

    Rectangle {
        anchors.fill: parent
        anchors.margins: -8
        radius: 16
        color: hover.hovered ? Theme.navHover : "transparent"
        Behavior on color { ColorAnimation { duration: Theme.hoverMs } }
    }

    Cover {
        id: art
        width: parent.width
        height: root.artHeight
        round: 6
        icon: "play"
        source: App.remote(root.thumb)
    }

    Rectangle {
        visible: root.progress > 0.005
        anchors.left: art.left
        anchors.right: art.right
        anchors.bottom: art.bottom
        height: 4
        color: Qt.rgba(1, 1, 1, 0.25)
        Rectangle { width: parent.width * Math.min(1, root.progress); height: parent.height; color: Theme.accent }
    }

    Rectangle {
        visible: root.duration.length > 0
        anchors.right: art.right
        anchors.bottom: art.bottom
        anchors.margins: 8
        width: durationText.implicitWidth + 12
        height: 20
        radius: 6
        color: Qt.rgba(0, 0, 0, 0.78)
        Text {
            id: durationText
            anchors.centerIn: parent
            text: root.duration
            color: "#FFFFFF"
            font.family: Theme.fontFamily
            font.pixelSize: 11
            font.weight: Font.DemiBold
        }
    }

    Item {
        id: info
        y: art.height + 12
        width: parent.width
        height: 76

        Item {
            id: avatarSlot
            visible: root.showAvatar
            width: root.showAvatar ? 36 : 0
            height: 36
            Cover {
                anchors.fill: parent
                visible: root.avatar.length > 0
                round: 50
                icon: "person"
                source: App.remote(root.avatar)
            }
            Rectangle {
                anchors.fill: parent
                visible: root.avatar.length === 0
                radius: width / 2
                color: Theme.pillHover
                Text {
                    anchors.centerIn: parent
                    text: root.channel.length > 0 ? root.channel.charAt(0).toUpperCase() : "?"
                    color: Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: 14
                    font.weight: Font.Medium
                }
            }
        }

        Column {
            anchors.left: avatarSlot.right
            anchors.leftMargin: root.showAvatar ? 12 : 0
            anchors.right: parent.right
            anchors.rightMargin: 22
            spacing: 3
            Text {
                width: parent.width
                text: root.title
                maximumLineCount: 2
                wrapMode: Text.WordWrap
                elide: Text.ElideRight
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 14
                font.weight: Font.Medium
                lineHeight: 1.12
            }
            Text {
                width: parent.width
                visible: text.length > 0
                text: root.channel
                elide: Text.ElideRight
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }
            Text {
                width: parent.width
                visible: text.length > 0
                text: root.meta
                elide: Text.ElideRight
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }
        }

        Rectangle {
            anchors.right: parent.right
            anchors.rightMargin: -6
            y: -2
            width: 28
            height: 28
            radius: 14
            color: moreHover.hovered ? Theme.pillHover : "transparent"
            opacity: hover.hovered || moreHover.hovered ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.hoverMs } }
            Icon { anchors.centerIn: parent; name: "more"; size: 18; color: Theme.textSecondary; rotation: 90 }
            HoverHandler { id: moreHover; cursorShape: Qt.PointingHandCursor }
            TapHandler {
                onTapped: {
                    const p = parent.mapToItem(null, 0, parent.height)
                    root.menuRequested(p.x - 190, p.y)
                }
            }
        }
    }

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    Timer { interval: 220; running: hover.hovered; repeat: false; onTriggered: root.hinted() }
    TapHandler { onTapped: root.clicked() }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (point) => {
            const p = root.mapToItem(null, point.position.x, point.position.y)
            root.menuRequested(p.x, p.y)
        }
    }
}
