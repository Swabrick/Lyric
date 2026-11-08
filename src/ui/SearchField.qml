import QtQuick

// The pill-shaped search box in the top bar.
Rectangle {
    id: root

    property alias text: input.text
    readonly property bool inputFocused: input.activeFocus
    property string placeholder: qsTr("Search songs, artists, albums...")
    signal accepted()
    signal cleared()
    signal navigate(int delta)   // Up / Down in the box (moves through the dropdown)
    signal escaped()
    signal clicked()             // the box was clicked (it may already have the focus)

    implicitHeight: Theme.searchHeight
    radius: height / 2
    color: input.activeFocus || hover.hovered ? Theme.pillHover : Theme.pill
    border.width: input.activeFocus ? 1 : 0
    border.color: Theme.accent

    Behavior on color { ColorAnimation { duration: Theme.hoverMs } }
    Behavior on border.color { ColorAnimation { duration: Theme.hoverMs } }

    function focusField() { input.forceActiveFocus() }
    // Empties the box and takes the keyboard focus away from it.
    function reset() {
        input.text = ""
        input.focus = false
        if (input.activeFocus)
            root.forceActiveFocus()
    }

    Icon {
        x: 16
        anchors.verticalCenter: parent.verticalCenter
        name: "search"
        size: 18
        color: Theme.textSecondary
    }

    TextInput {
        id: input
        x: 48
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width - 48 - 44
        clip: true
        color: Theme.textPrimary
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentText
        font.family: Theme.fontFamily
        font.pixelSize: 13
        font.weight: Font.Medium
        onAccepted: root.accepted()
        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Down) { root.navigate(1); event.accepted = true }
            else if (event.key === Qt.Key_Up) { root.navigate(-1); event.accepted = true }
            else if (event.key === Qt.Key_Escape) { root.escaped(); event.accepted = true }
        }

        Text {
            visible: !input.text.length
            anchors.verticalCenter: parent.verticalCenter
            text: root.placeholder
            color: Theme.textPlaceholder
            font: input.font
        }
    }

    // Clear button, only while there is text.
    Item {
        visible: input.text.length > 0
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        width: 24
        height: 24

        Icon { anchors.centerIn: parent; name: "close"; size: 14; color: Theme.textSecondary }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        TapHandler {
            onTapped: {
                input.text = ""
                root.cleared()
            }
        }
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.IBeamCursor
    }
    TapHandler { onTapped: { input.forceActiveFocus(); root.clicked() } }
}
