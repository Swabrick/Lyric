import QtQuick

// Edit the local profile: the name and picture shown in the top bar.
Item {
    id: root

    property var settings
    property bool opened: false

    anchors.fill: parent
    visible: opened
    z: 1100

    function open() {
        nameInput.text = settings ? settings.profileName : ""
        opened = true
        nameInput.forceActiveFocus()
    }
    function close() { opened = false }
    function commit() {
        if (settings) settings.profileName = nameInput.text
        close()
    }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.55) }
    MouseArea { anchors.fill: parent; onPressed: root.close() }

    Rectangle {
        anchors.centerIn: parent
        width: 400
        height: 292
        radius: 16
        color: "#161A1C"
        border.width: 1
        border.color: Theme.panelBorder
        MouseArea { anchors.fill: parent }

        Text {
            x: 24
            y: 22
            text: qsTr("Your profile")
            color: Theme.textPrimary
            font.family: Theme.fontFamily
            font.pixelSize: 16
            font.weight: Font.Medium
        }
        Avatar {
            id: preview
            x: 24
            y: 66
            size: 72
            name: nameInput.text
            source: root.settings ? root.settings.profilePicture : ""
        }
        Column {
            x: 118
            y: 70
            spacing: 8
            PillButton { text: qsTr("Choose picture"); icon: "person"; onClicked: pictureLoader.active = true }
            PillButton {
                text: qsTr("Remove picture")
                visible: root.settings && root.settings.profilePicture.toString().length > 0
                onClicked: root.settings.profilePicture = ""
            }
        }
        Text {
            x: 24
            y: 156
            text: qsTr("Name")
            color: Theme.textTertiary
            font.family: Theme.fontFamily
            font.pixelSize: 12
        }
        Rectangle {
            x: 24
            y: 178
            width: parent.width - 48
            height: 38
            radius: 19
            color: Theme.pill
            border.width: nameInput.activeFocus ? 1 : 0
            border.color: Theme.accent
            TextInput {
                id: nameInput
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
                onAccepted: root.commit()
                Keys.onEscapePressed: root.close()
            }
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: 24
            y: 238
            spacing: 10
            PillButton { text: qsTr("Cancel"); onClicked: root.close() }
            PillButton { text: qsTr("Save"); primary: true; onClicked: root.commit() }
        }
    }

    // The picture dialog is loaded on demand, like the folder dialog.
    Loader {
        id: pictureLoader
        active: false
        source: "PicturePicker.qml"
        onLoaded: item.open()
    }
    Connections {
        target: pictureLoader.item
        ignoreUnknownSignals: true
        function onChosen(file) { if (root.settings) root.settings.profilePicture = file }
    }
}
