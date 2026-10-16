import QtQuick

// A playlist in the sidebar: cover thumbnail, name, song count.
Rectangle {
    id: root

    property string title: ""
    property string subtitle: ""
    property url cover: ""
    property string icon: "note"
    signal clicked()

    height: 54
    radius: Theme.rowRadius
    color: hover.hovered ? Theme.navHover : "transparent"

    Behavior on color { ColorAnimation { duration: Theme.hoverMs } }

    Rectangle {
        id: thumb
        x: 8
        anchors.verticalCenter: parent.verticalCenter
        width: 36
        height: 36
        radius: Theme.thumbRadius
        clip: true
        gradient: Gradient {
            GradientStop { position: 0; color: root.icon === "heart" ? "#D7CDC6" : "#3A2F2B" }
            GradientStop { position: 1; color: root.icon === "heart" ? "#8F857F" : "#1B1718" }
        }

        Image {
            anchors.fill: parent
            source: root.cover
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            visible: status === Image.Ready
        }
        Icon {
            anchors.centerIn: parent
            name: root.icon
            filled: root.icon === "heart"
            size: root.icon === "heart" ? 18 : 16
            color: root.icon === "heart" ? "#5A504A" : Theme.accent
            opacity: root.icon === "heart" ? 0.9 : 0.55
            visible: root.cover == ""
        }
    }

    Column {
        anchors.left: thumb.right
        anchors.leftMargin: 12
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        Text {
            width: parent.width
            text: root.title
            elide: Text.ElideRight
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: Math.round(Theme.fontSmall + 0.5)
            font.weight: Font.Medium
        }
        Text {
            width: parent.width
            text: root.subtitle
            elide: Text.ElideRight
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: Math.round(Theme.fontCaption)
        }
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler { onTapped: root.clicked() }
}
