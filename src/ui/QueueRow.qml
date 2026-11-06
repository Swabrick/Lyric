import QtQuick

// One row of the "Up Next" list. Click to play it now; on hover the rows that
// are still waiting show move-up / move-down / remove buttons.
Rectangle {
    id: row

    required property int index
    required property var model
    property var player
    property int rowCount: 0
    readonly property int playingRow: player ? player.queue.currentRow : 0

    height: 52
    opacity: model.played ? 0.55 : 1  // songs that already played are shown dimmed
    radius: 10
    color: model.current ? "#333130" : (hover.hovered ? Qt.rgba(1, 1, 1, 0.05) : "transparent")
    Behavior on color { ColorAnimation { duration: Theme.hoverMs } }

    readonly property bool editable: model.editable
    readonly property bool showTools: hover.hovered && editable

    Rectangle {
        visible: row.model.current
        width: 2
        height: parent.height
        radius: 1
        color: Theme.accentBright
    }

    Item {
        id: thumb
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        width: 38
        height: 38

        Rectangle { anchors.fill: parent; radius: Theme.thumbRadius; color: "#1B1718" }
        Icon { anchors.centerIn: parent; name: "note"; size: 16; color: Theme.accent; opacity: 0.5; visible: art.status !== Image.Ready }
        Image {
            id: art
            anchors.fill: parent
            source: row.model.cover.toString().length > 0 ? row.model.cover + "?round=16" : ""
            sourceSize: Qt.size(76, 76)
            asynchronous: true
            cache: false
        }
    }

    Column {
        anchors.left: thumb.right
        anchors.leftMargin: 12
        anchors.right: tools.left
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        Text {
            width: parent.width
            text: row.model.title
            elide: Text.ElideRight
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
        }
        Text {
            width: parent.width
            visible: text.length > 0
            text: row.model.artist
            elide: Text.ElideRight
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 11
        }
    }

    Item {
        id: tools
        z: 2
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        width: row.showTools ? 78 : durationText.implicitWidth
        height: 28

        Text {
            id: durationText
            visible: !row.showTools
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: row.model.durationText
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 12
        }
        Row {
            visible: row.showTools
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Repeater {
                model: [
                    { icon: "chevronDown", flip: true, enabled: row.index > row.playingRow + 1, action: "up" },
                    { icon: "chevronDown", flip: false, enabled: row.index < row.rowCount - 1, action: "down" },
                    { icon: "close", flip: false, enabled: true, action: "remove" }
                ]
                delegate: Item {
                    required property var modelData
                    width: 25
                    height: 28
                    opacity: modelData.enabled ? 1 : 0.3
                    Icon {
                        anchors.centerIn: parent
                        name: modelData.icon
                        size: 15
                        rotation: modelData.flip ? 180 : 0
                        color: toolHover.hovered ? Theme.accentBright : Theme.textSecondary
                    }
                    HoverHandler { id: toolHover; enabled: modelData.enabled; cursorShape: Qt.PointingHandCursor }
                    TapHandler {
                        enabled: modelData.enabled
                        onTapped: {
                            if (modelData.action === "up") row.player.moveQueueRow(row.index, row.index - 1)
                            else if (modelData.action === "down") row.player.moveQueueRow(row.index, row.index + 1)
                            else row.player.removeQueueRow(row.index)
                        }
                    }
                }
            }
        }
    }

    HoverHandler { id: hover; cursorShape: row.model.current ? Qt.ArrowCursor : Qt.PointingHandCursor }
    TapHandler {
        // Child tool taps are also observed by parent TapHandlers in some Qt input paths.
        // Never treat a tap inside the controls strip as a request to play this row.
        onTapped: (point) => {
            const inTools = row.showTools && point.position.x >= tools.x;
            if (!inTools && !row.model.current) row.player.playQueueRow(row.index);
        }
    }
}
