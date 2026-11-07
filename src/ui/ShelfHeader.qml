import QtQuick

// The heading of a row of music: the title on the left, and on the right an optional action pill and the
// two round arrows that scroll the row.
Item {
    id: root

    property string title: ""
    property string kicker: ""
    property string actionText: ""
    property bool canPrevious: true
    property bool canNext: true
    property bool showArrows: true
    signal actionClicked()
    signal previousClicked()
    signal nextClicked()

    height: kicker.length > 0 ? 52 : 36

    Column {
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        Text {
            visible: root.kicker.length > 0
            text: root.kicker.toUpperCase()
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 10
            font.letterSpacing: 1.3
            font.weight: Font.DemiBold
        }
        Text {
            text: root.title
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 22
            font.weight: Font.Medium
        }
    }

    Row {
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8

        Rectangle {
            visible: root.actionText.length > 0
            anchors.verticalCenter: parent.verticalCenter
            width: actionLabel.implicitWidth + 28
            height: 28
            radius: 14
            color: "transparent"
            border.width: 1
            border.color: actionHover.hovered ? Theme.textSecondary : Theme.panelBorder
            Text {
                id: actionLabel
                anchors.centerIn: parent
                text: root.actionText
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 12
                font.weight: Font.Medium
            }
            HoverHandler { id: actionHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.actionClicked() }
        }

        Repeater {
            model: root.showArrows ? 2 : 0
            delegate: Rectangle {
                required property int index
                readonly property bool allowed: index === 0 ? root.canPrevious : root.canNext
                anchors.verticalCenter: parent.verticalCenter
                width: 28
                height: 28
                radius: 14
                color: "transparent"
                border.width: 1
                border.color: Theme.panelBorder
                opacity: allowed ? 1 : 0.35
                Icon { anchors.centerIn: parent; name: index === 0 ? "arrowLeft" : "arrowRight"; size: 14; color: Theme.textPrimary }
                HoverHandler { cursorShape: allowed ? Qt.PointingHandCursor : Qt.ArrowCursor }
                TapHandler {
                    enabled: parent.allowed
                    onTapped: index === 0 ? root.previousClicked() : root.nextClicked()
                }
            }
        }
    }
}
