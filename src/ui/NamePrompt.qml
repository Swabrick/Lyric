import QtQuick

// A small dialog that asks for a name (new playlist). Open with ask(title, initial).
Item {
    id: root

    property string title: ""
    property bool opened: false
    signal accepted(string text)

    anchors.fill: parent
    visible: opened
    z: 1100

    function ask(heading, initial) {
        title = heading
        input.text = initial || ""
        opened = true
        input.forceActiveFocus()
        input.selectAll()
    }
    function close() { opened = false }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.55) }
    MouseArea { anchors.fill: parent; onPressed: root.close() }

    Rectangle {
        anchors.centerIn: parent
        width: 380
        height: 168
        radius: 16
        color: "#161A1C"
        border.width: 1
        border.color: Theme.panelBorder

        MouseArea { anchors.fill: parent }   // clicks inside must not close it

        Text {
            x: 24
            y: 22
            text: root.title
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 16
            font.weight: Font.Medium
        }
        Rectangle {
            x: 24
            y: 62
            width: parent.width - 48
            height: 38
            radius: 19
            color: Theme.pill
            border.width: input.activeFocus ? 1 : 0
            border.color: Theme.accent
            TextInput {
                id: input
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                verticalAlignment: TextInput.AlignVCenter
                color: Theme.textPrimary
                selectionColor: Theme.accent
                selectedTextColor: Theme.accentText
                font.family: Theme.fontFamily
                font.pixelSize: 14
                clip: true
                onAccepted: { root.accepted(text); root.close() }
                Keys.onEscapePressed: root.close()
            }
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: 24
            y: 118
            spacing: 10
            PillButton { text: qsTr("Cancel"); onClicked: root.close() }
            PillButton { text: qsTr("Create"); primary: true; onClicked: { root.accepted(input.text); root.close() } }
        }
    }
}
