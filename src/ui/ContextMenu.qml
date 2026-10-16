import QtQuick

// A pop-up menu placed over everything. Open it with openAt(x, y, items) where
// items is a list of { text, icon, header, run } (run is called when chosen).
Item {
    id: root

    property var items: []
    property bool opened: false

    anchors.fill: parent
    visible: opened
    z: 1000

    function openAt(x, y, list) {
        items = list
        // keep the menu inside the window
        const w = 230
        const h = Math.min(list.length * 34 + 12, root.height - 20)
        menu.x = Math.max(8, Math.min(x, root.width - w - 8))
        menu.y = Math.max(8, Math.min(y, root.height - h - 8))
        opened = true
    }
    function close() { opened = false }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: root.close()
    }

    Rectangle {
        id: menu
        width: 230
        height: Math.min(list.contentHeight + 12, root.height - 20)
        radius: 12
        color: "#1A1E20"
        border.width: 1
        border.color: Theme.panelBorder

        // Presses on the menu itself must not reach the "click outside to close" area below.
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

        ListView {
            id: list
            anchors.fill: parent
            anchors.margins: 6
            clip: true
            interactive: contentHeight > height
            model: root.items
            delegate: Rectangle {
                id: item
                required property var modelData
                width: list.width
                height: modelData.header ? 28 : 34
                radius: 8
                color: !modelData.header && itemHover.hovered ? Qt.rgba(1, 1, 1, 0.08) : "transparent"

                Row {
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    Icon {
                        visible: !!item.modelData.icon
                        name: item.modelData.icon || ""
                        size: 16
                        filled: item.modelData.icon === "play"
                        color: Theme.accent
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Text {
                        text: item.modelData.text
                        color: item.modelData.header ? Theme.textTertiary : Theme.textPrimary
                        font.family: Theme.fontFamily
                        font.pixelSize: item.modelData.header ? 11 : 13
                        font.weight: item.modelData.header ? Font.Medium : Font.Normal
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                HoverHandler { id: itemHover; enabled: !item.modelData.header; cursorShape: Qt.PointingHandCursor }
                TapHandler {
                    enabled: !item.modelData.header
                    onTapped: {
                        root.close()
                        if (item.modelData.run) item.modelData.run()
                    }
                }
            }
        }
    }
}
