import QtQuick
import QtQuick.Window
import Lyric.UI

// Settings. For now: the music library (which folders are scanned).
PageFrame {
    id: page

    property var library
    property var player
    title: qsTr("Settings")
    hasSide: false

    Flickable {
        anchors.fill: parent
        contentHeight: column.height + 20
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: column
            width: parent.width
            spacing: 14

            Text {
                text: qsTr("Music library")
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 16
                font.weight: Font.Medium
            }
            Text {
                width: parent.width
                wrapMode: Text.WordWrap
                text: qsTr("Lyric scans these folders (including sub-folders) and keeps the library up to date each time it starts.")
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }

            Repeater {
                model: page.library ? page.library.folders : []
                delegate: Rectangle {
                    required property string modelData
                    width: column.width
                    height: 44
                    radius: 10
                    color: Theme.pill

                    Icon { x: 14; anchors.verticalCenter: parent.verticalCenter; name: "folder"; size: 18; color: Theme.accent }
                    Text {
                        x: 44
                        width: parent.width - 44 - 52
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData
                        elide: Text.ElideMiddle
                        color: Theme.textPrimary
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                    }
                    Item {
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: 32
                        height: 32
                        Icon { anchors.centerIn: parent; name: "trash"; size: 17; color: removeHover.hovered ? Theme.accentBright : Theme.textSecondary }
                        HoverHandler { id: removeHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: page.library.removeFolder(modelData) }
                    }
                }
            }

            Text {
                visible: page.library && page.library.folders.length === 0
                text: qsTr("No folders yet.")
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 13
            }

            Row {
                spacing: 10
                PillButton { text: qsTr("Add music folder"); icon: "folder"; primary: true; onClicked: App.addMusicFolder() }
                PillButton {
                    text: page.library && page.library.scanning ? qsTr("Stop scanning") : qsTr("Rescan now")
                    enabled: page.library && (page.library.scanning || page.library.folders.length > 0)
                    onClicked: page.library.scanning ? page.library.cancelScan() : page.library.rescan()
                }
            }

            // Progress while scanning, otherwise what the last scan did.
            Column {
                width: parent.width
                spacing: 8
                visible: page.library && (page.library.scanning || page.library.lastScanSummary.length > 0)

                Rectangle {
                    visible: page.library && page.library.scanning
                    width: parent.width
                    height: 4
                    radius: 2
                    color: Qt.rgba(1, 1, 1, 0.12)
                    Rectangle {
                        height: parent.height
                        radius: 2
                        width: parent.width * (page.library ? page.library.scanProgress : 0)
                        color: Theme.accent
                        Behavior on width { NumberAnimation { duration: 120 } }
                    }
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: page.library ? (page.library.scanning ? page.library.scanStatus : page.library.lastScanSummary) : ""
                    color: Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                }
            }

            Text {
                text: page.library ? qsTr("%n song(s) in the library", "", page.library.trackCount) : ""
                color: Theme.textTertiary
                font.family: Theme.fontFamily
                font.pixelSize: 12
            }
        }
    }
}
