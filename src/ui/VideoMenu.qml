import QtQuick

// A small pop-up list used by the video controls (audio track, subtitles).
// `options` is a list of { id, label, selected }; picked(id) is emitted on a click.
Rectangle {
    id: root

    property string title: ""
    property var options: []
    property bool showDelay: false      // subtitles: show the delay row
    property real delay: 0
    signal picked(int id)
    signal delayStep(real seconds)
    signal delayReset()
    signal closeRequested()

    width: 300
    height: Math.min(360, header.height + list.contentHeight + (showDelay ? 52 : 0) + 20)
    radius: 12
    color: Qt.rgba(0.06, 0.07, 0.08, 0.96)
    border.width: 1
    border.color: Qt.rgba(1, 1, 1, 0.10)

    Text {
        id: header
        x: 16
        y: 12
        text: root.title
        color: Theme.textPrimary
        font.family: Theme.fontFamily
        font.pixelSize: 13
        font.weight: Font.Medium
    }
    Icon {
        anchors.right: parent.right
        anchors.rightMargin: 12
        y: 12
        name: "close"
        size: 16
        color: closeHover.hovered ? Theme.accentBright : Theme.textTertiary
        HoverHandler { id: closeHover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: root.closeRequested() }
    }

    ListView {
        id: list
        x: 6
        y: header.y + header.height + 8
        width: parent.width - 12
        height: parent.height - y - (root.showDelay ? 56 : 8)
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: root.options
        delegate: Rectangle {
            required property var modelData
            width: list.width
            height: 34
            radius: 8
            color: rowHover.hovered ? Qt.rgba(1, 1, 1, 0.07) : "transparent"
            Rectangle {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                width: 7
                height: 7
                radius: 3.5
                color: Theme.accentBright
                visible: modelData.selected
            }
            Text {
                x: 28
                width: parent.width - 40
                anchors.verticalCenter: parent.verticalCenter
                text: modelData.label
                elide: Text.ElideRight
                color: modelData.selected ? Theme.accentBright : Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 13
            }
            HoverHandler { id: rowHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.picked(modelData.id) }
        }
    }

    // Subtitle delay: - / value / + (50 ms steps), click the value to reset.
    Row {
        visible: root.showDelay
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 10
        spacing: 12
        PillButton { text: "−"; onClicked: root.delayStep(-0.05) }
        Text {
            width: 96
            height: 32
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: qsTr("Delay %1 s").arg((root.delay >= 0 ? "+" : "") + root.delay.toFixed(2))
            color: root.delay === 0 ? Theme.textSecondary : Theme.accentBright
            font.family: Theme.fontFamily
            font.pixelSize: 12
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.delayReset() }
        }
        PillButton { text: "+"; onClicked: root.delayStep(0.05) }
    }
}
