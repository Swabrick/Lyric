import QtQuick

// "Queue" card in the right-hand column: the playing track, then what is next.
Panel {
    id: root

    property var player

    fill: Theme.sidePanelBg

    Row {
        x: 16
        y: 28 - height / 2
        spacing: 8
        Icon { name: "bars"; size: 16; color: Theme.accent; anchors.verticalCenter: parent.verticalCenter }
        Text {
            text: qsTr("Queue")
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 15
            font.weight: Font.Medium
        }
    }
    Text {
        anchors.right: parent.right
        anchors.rightMargin: 16
        y: 28 - height / 2
        text: root.player && root.player.queue.count > 0
              ? qsTr("%n song(s)", "", root.player.queue.count - root.player.queue.currentRow) : ""
        color: Theme.textTertiary
        font.family: Theme.fontFamily
        font.pixelSize: 11
    }

    ListView {
        id: list
        x: 8
        y: 52
        width: parent.width - 16
        height: parent.height - 52 - 8
        clip: true
        model: root.player ? root.player.queue : null
        boundsBehavior: Flickable.StopAtBounds
        spacing: 2

        // Songs that already played sit above the playing one: after every rebuild show the playing one first.
        Connections {
            target: root.player ? root.player.queue : null
            function onItemsReset() {
                Qt.callLater(function() {
                    if (root.player && root.player.queue.count > 0)
                        list.positionViewAtIndex(root.player.queue.currentRow, ListView.Beginning)
                })
            }
        }

        delegate: Rectangle {
            id: row
            required property int index
            required property var model

            width: list.width
            height: 52
            radius: 10
            opacity: model.played ? 0.55 : 1
            color: model.current ? "#333130" : (hover.hovered ? Qt.rgba(1, 1, 1, 0.04) : "transparent")
            Behavior on color { ColorAnimation { duration: Theme.hoverMs } }

            // Bright edge on the playing track's row.
            Rectangle {
                visible: row.model.current
                width: 2
                height: parent.height
                radius: 1
                color: Theme.accentBright
            }

            // Two little bars on the playing track's row.
            Row {
                visible: row.model.current
                x: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Repeater {
                    model: 2
                    Rectangle { width: 2; height: 12; radius: 1; color: Theme.accentBright }
                }
            }

            Rectangle {
                id: thumb
                x: 22
                anchors.verticalCenter: parent.verticalCenter
                width: 38
                height: 38
                radius: Theme.thumbRadius
                color: "#1B1718"

                Icon {
                    anchors.centerIn: parent
                    name: "note"
                    size: 16
                    color: Theme.accent
                    opacity: 0.5
                    visible: art.status !== Image.Ready
                }
                Image {
                    id: art
                    anchors.fill: parent
                    source: row.model.cover.toString().length > 0 ? row.model.cover + "?round=16" : ""
                    sourceSize: Qt.size(76, 76)
                    asynchronous: true
                    cache: false
                    fillMode: Image.Stretch
                }
            }

            Column {
                anchors.left: thumb.right
                anchors.leftMargin: 12
                anchors.right: duration.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width
                    text: row.model.title
                    elide: Text.ElideRight
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: Math.round(12.5)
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

            Text {
                id: duration
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: row.model.durationText
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: Math.round(11.5)
            }

            HoverHandler { id: hover; cursorShape: row.model.current ? Qt.ArrowCursor : Qt.PointingHandCursor }
            TapHandler { onTapped: root.player.playQueueRow(row.index) }
        }
    }
}
