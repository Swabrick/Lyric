import QtQuick
import Lyric.UI

// "Up next" for video, the counterpart of the music queue: what is playing, the videos you chose to watch next
// (reorder or remove them), and suggestions from your feed to play or add.
Rectangle {
    id: root
    property var video
    radius: Theme.panelRadius
    color: Theme.sidePanelBg
    border.width: 1
    border.color: Theme.panelBorder
    clip: true

    readonly property var queueList: video ? video.queue : []
    readonly property var suggestionList: video ? video.suggestions : []

    // One video in a list: picture, title, channel and length; hover shows what can be done with it.
    component VideoRow: Item {
        id: row
        required property var entry
        property bool playing: false
        property bool canMove: false
        property bool isFirst: false
        property bool isLast: false
        property string primaryIcon: ""      // "plus" to add, "close" to remove
        signal activated()
        signal primary()
        signal moveUp()
        signal moveDown()
        width: 300
        height: 66

        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: 6
            anchors.rightMargin: 6
            radius: 10
            color: row.playing ? Theme.navActive : (hover.hovered ? Theme.navHover : "transparent")
            Behavior on color { ColorAnimation { duration: Theme.hoverMs } }
        }
        Cover {
            id: pic
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            width: 86
            height: 48
            round: 7
            tint: "#2A2425"
            source: App.remote(row.entry.thumb || "")
        }
        Rectangle {
            visible: (row.entry.duration || "").length > 0
            anchors.right: pic.right
            anchors.bottom: pic.bottom
            anchors.margins: 3
            width: dur.width + 8
            height: 15
            radius: 4
            color: "#CC000000"
            Text { id: dur; anchors.centerIn: parent; text: row.entry.duration || ""; color: "white"; font.pixelSize: 10; font.family: Theme.fontFamily }
        }
        Column {
            anchors.left: pic.right
            anchors.leftMargin: 10
            anchors.right: parent.right
            anchors.rightMargin: hover.hovered ? actions.width + 18 : 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text {
                width: parent.width
                text: row.entry.title || ""
                elide: Text.ElideRight
                maximumLineCount: 2
                wrapMode: Text.Wrap
                color: row.playing ? Theme.accentBright : Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 12
                font.weight: Font.Medium
            }
            Text {
                width: parent.width
                text: row.entry.subtitle || ""
                elide: Text.ElideRight
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 11
            }
        }
        Row {
            id: actions
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            opacity: hover.hovered ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 100 } }
            Repeater {
                model: [
                    { icon: "back", rot: 90, show: row.canMove && !row.isFirst, tip: "up" },
                    { icon: "back", rot: -90, show: row.canMove && !row.isLast, tip: "down" },
                    { icon: row.primaryIcon, rot: 0, show: row.primaryIcon.length > 0, tip: "primary" }
                ]
                delegate: Rectangle {
                    required property var modelData
                    visible: modelData.show
                    width: modelData.show ? 26 : 0
                    height: 26
                    radius: 13
                    color: btnHover.hovered ? Theme.pillHover : Theme.pill
                    Icon { anchors.centerIn: parent; name: modelData.icon; size: 14; color: Theme.textPrimary; rotation: modelData.rot }
                    HoverHandler { id: btnHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler {
                        onTapped: modelData.tip === "up" ? row.moveUp() : modelData.tip === "down" ? row.moveDown() : row.primary()
                    }
                }
            }
        }
        HoverHandler { id: hover }
        TapHandler { onTapped: row.activated() }
    }

    // header
    Item {
        id: header
        width: parent.width
        height: 56
        Text {
            x: 18
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Up next")
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSection
            font.weight: Font.Medium
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Autoplay")
                color: Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }
            ToggleSwitch { anchors.verticalCenter: parent.verticalCenter; checked: root.video ? root.video.autoplay : true; onToggled: (on) => root.video.autoplay = on }
        }
    }

    Flickable {
        id: scroller
        x: 0
        y: header.height
        width: parent.width
        height: parent.height - header.height
        contentWidth: width
        contentHeight: stack.height + 12
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (event) => {
                const dy = event.pixelDelta.y !== 0 ? event.pixelDelta.y : event.angleDelta.y / 120 * 90
                scroller.contentY = Math.max(0, Math.min(Math.max(0, scroller.contentHeight - scroller.height), scroller.contentY - dy))
                event.accepted = true
            }
        }
        Column {
            id: stack
            width: scroller.width

            // Now playing
            Item {
                width: parent.width
                height: nowRow.height + 8
                visible: root.video && root.video.active
                Item {
                    id: nowRow
                    width: parent.width
                    height: 66
                    Rectangle {
                        anchors.fill: parent
                        anchors.leftMargin: 6
                        anchors.rightMargin: 6
                        radius: 10
                        color: Theme.navActive
                    }
                    Cover {
                        id: nowPic
                        x: 14
                        anchors.verticalCenter: parent.verticalCenter
                        width: 86
                        height: 48
                        round: 7
                        tint: "#2A2425"
                        source: root.video ? App.remote(root.video.thumb) : ""
                    }
                    Column {
                        anchors.left: nowPic.right
                        anchors.leftMargin: 10
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Text { text: qsTr("NOW PLAYING"); color: Theme.accent; font.family: Theme.fontFamily; font.pixelSize: 10; font.letterSpacing: 1.0 }
                        Text { width: parent.width; text: root.video ? root.video.title : ""; elide: Text.ElideRight; color: Theme.textPrimary; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.Medium }
                        Text { width: parent.width; text: root.video ? root.video.subtitle : ""; elide: Text.ElideRight; color: Theme.textTertiary; font.family: Theme.fontFamily; font.pixelSize: 11 }
                    }
                }
            }

            // Queue
            Item {
                visible: root.queueList.length > 0
                width: parent.width
                height: visible ? 36 : 0
                Text { x: 18; anchors.verticalCenter: parent.verticalCenter; text: qsTr("In your queue"); color: Theme.textSecondary; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.Medium }
                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 18
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Clear")
                    color: clearHover.hovered ? Theme.textPrimary : Theme.textTertiary
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    HoverHandler { id: clearHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: root.video.clearQueue() }
                }
            }
            Repeater {
                model: root.queueList
                delegate: VideoRow {
                    required property var modelData
                    required property int index
                    width: stack.width
                    entry: modelData
                    canMove: root.queueList.length > 1
                    isFirst: index === 0
                    isLast: index === root.queueList.length - 1
                    primaryIcon: "close"
                    onActivated: root.video.playFromQueue(index)
                    onPrimary: root.video.removeFromQueue(index)
                    onMoveUp: root.video.moveInQueue(index, index - 1)
                    onMoveDown: root.video.moveInQueue(index, index + 1)
                }
            }

            // Suggestions
            Item {
                visible: root.suggestionList.length > 0
                width: parent.width
                height: visible ? 40 : 0
                Text { x: 18; anchors.bottom: parent.bottom; anchors.bottomMargin: 6; text: root.queueList.length > 0 ? qsTr("Suggested") : qsTr("Suggested for you"); color: Theme.textSecondary; font.family: Theme.fontFamily; font.pixelSize: 12; font.weight: Font.Medium }
            }
            Repeater {
                model: root.suggestionList
                delegate: VideoRow {
                    required property var modelData
                    required property int index
                    width: stack.width
                    entry: modelData
                    primaryIcon: "plus"
                    onActivated: root.video.playSuggestion(index)
                    onPrimary: root.video.queueSuggestion(index)
                }
            }
            Text {
                visible: root.queueList.length === 0 && root.suggestionList.length === 0
                width: parent.width - 36
                x: 18
                topPadding: 20
                wrapMode: Text.WordWrap
                text: qsTr("Nothing is queued. Use \u201CAdd to queue\u201D on a video to line it up here.")
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }
        }
    }
}
