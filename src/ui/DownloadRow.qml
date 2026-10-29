import QtQuick

// One download in the Downloads panel: what, how, how far, and the buttons that make sense now.
Item {
    id: root

    property string thumb: ""
    property string title: ""
    property string label: ""
    property string state: "queued"
    property real progress: 0
    property string detail: ""
    signal cancelRequested()
    signal retryRequested()
    signal removeRequested()
    signal showRequested()

    readonly property bool busy: state === "queued" || state === "running" || state === "converting"

    height: 62

    Cover {
        id: art
        y: 4
        width: 40
        height: 40
        round: 12
        source: App.remote(root.thumb)
    }

    Column {
        anchors.left: art.right
        anchors.leftMargin: 10
        anchors.right: actions.left
        anchors.rightMargin: 8
        y: 2
        spacing: 2
        Text {
            width: parent.width
            text: root.title
            elide: Text.ElideRight
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 12
            font.weight: Font.Medium
        }
        Text {
            width: parent.width
            text: root.label
            elide: Text.ElideRight
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 10
        }
        Item {
            width: parent.width
            height: 6
            visible: root.busy
            Rectangle { anchors.fill: parent; radius: 3; color: Theme.pill }
            Rectangle {
                width: parent.width * (root.state === "queued" ? 0 : Math.max(0.03, root.progress))
                height: parent.height
                radius: 3
                color: Theme.accent
                Behavior on width { NumberAnimation { duration: 160 } }
            }
        }
        Text {
            width: parent.width
            text: root.detail
            elide: Text.ElideRight
            color: root.state === "failed" ? "#E8A090" : Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 10
        }
    }

    Row {
        id: actions
        anchors.right: parent.right
        y: 6
        spacing: 2
        Repeater {
            model: root.busy ? ["close"] : (root.state === "done" ? ["folder", "close"] : ["refresh", "close"])
            delegate: Rectangle {
                required property string modelData
                width: 26
                height: 26
                radius: 13
                color: h.hovered ? Theme.pillHover : "transparent"
                Icon { anchors.centerIn: parent; name: modelData; size: 15; color: Theme.textSecondary }
                HoverHandler { id: h; cursorShape: Qt.PointingHandCursor }
                TapHandler {
                    onTapped: {
                        if (modelData === "close") (root.busy ? root.cancelRequested() : root.removeRequested())
                        else if (modelData === "refresh") root.retryRequested()
                        else root.showRequested()
                    }
                }
            }
        }
    }
}
