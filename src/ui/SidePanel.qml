import QtQuick

// A card in the right-hand column: a title, an optional "See all" link, and content.
Panel {
    id: root

    property string title: ""
    property string actionText: ""
    signal actionClicked()

    default property alias content: body.data

    fill: Theme.sidePanelBg

    Text {
        x: 16
        y: 20
        text: root.title
        color: Theme.textPrimary
        font.family: Theme.fontFamily
        font.pixelSize: Math.round(Theme.fontSection - 1)
        font.weight: Font.Medium
    }

    Row {
        visible: root.actionText.length > 0
        anchors.right: parent.right
        anchors.rightMargin: 16
        y: 21
        spacing: 4

        Text {
            text: root.actionText
            color: Theme.textSecondary
            font.family: Theme.fontFamily
            font.pixelSize: Math.round(Theme.fontSmall)
            anchors.verticalCenter: parent.verticalCenter
        }
        Icon { name: "arrowRight"; size: 13; color: Theme.textSecondary; anchors.verticalCenter: parent.verticalCenter }

        HoverHandler { cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: root.actionClicked() }
    }

    Item {
        id: body
        x: 16
        y: 52
        width: parent.width - 32
        height: parent.height - 52 - 14
    }
}
