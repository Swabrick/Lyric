import QtQuick

// "Discover More": the artist of the playing song and what else the library
// holds by them. (The streaming mockup's "Follow" becomes "Shuffle" here.)
SidePanel {
    id: root

    property var player
    property var library

    readonly property string artistName: player ? player.artist : ""
    readonly property int songCount: library && artistName.length > 0 ? library.artistSongCount(artistName) : 0

    title: qsTr("Discover More")
    visible: artistName.length > 0

    Row {
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: -8
        width: parent.width
        spacing: 12

        Rectangle {
            width: 40
            height: 40
            radius: 20
            clip: true
            color: "#1B1718"
            anchors.verticalCenter: parent.verticalCenter
            Image {
                anchors.fill: parent
                source: root.player && root.player.coverUrl.toString().length > 0 ? root.player.coverUrl + "?round=0" : ""
                sourceSize: Qt.size(80, 80)
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                cache: false
            }
        }
        Column {
            width: parent.width - 40 - 12 - shuffleButton.width - 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text {
                width: parent.width
                text: root.artistName
                elide: Text.ElideRight
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 13
            }
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: qsTr("%n song(s) in your library", "", root.songCount)
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 11
            }
        }
        PillButton {
            id: shuffleButton
            anchors.verticalCenter: parent.verticalCenter
            implicitHeight: 28
            text: qsTr("Shuffle")
            enabled: root.songCount > 0
            onClicked: root.library.playArtist(root.artistName, true)
        }
    }
    onActionClicked: if (library) library.openArtist(artistName)
}
