import QtQuick

// The left rail, drawn as a rounded "island" like the other panels: logo, the main destinations (Discover,
// Home, Library, Downloads), then Liked Songs and the user's own playlists, and Settings. There is no
// separate "Playlists" destination: the list below is the playlists.
// Positions inside the island are measured from the mockups (see Theme.qml).
Item {
    id: root

    property string currentPage: "home"
    property bool showPlaylists: true
    // A ListModel (or any model) with roles: title, subtitle, cover.
    property var playlists: null

    signal navigate(string page)
    signal playlistClicked(int index)
    signal addPlaylistClicked()

    // The island: a rounded panel inset from the window edge, with a gap to the page beside it.
    Panel {
        id: island
        x: 8
        y: 8
        width: parent.width - 8 - 2
        height: parent.height - 8 - Theme.windowMarginBottom
        fill: Theme.sidebarBg

        Text {
            x: 21
            y: 32 - height / 2
            text: "LYRIC"
            color: Theme.accent
            font.family: Theme.fontFamily
            font.pixelSize: 19
            font.weight: Font.Medium
            font.letterSpacing: 5.2
        }

        Column {
            id: nav
            x: 5
            y: 69
            spacing: Theme.navItemSpacing

            NavItem { icon: "discover"; text: qsTr("Discover"); active: root.currentPage === "discover"; onClicked: root.navigate("discover") }
            NavItem { icon: "home"; text: qsTr("Home"); active: root.currentPage === "home"; onClicked: root.navigate("home") }
            NavItem { icon: "library"; text: qsTr("Library"); active: root.currentPage === "library"; onClicked: root.navigate("library") }
            NavItem { icon: "download"; text: qsTr("Downloads"); active: root.currentPage === "downloads"; onClicked: root.navigate("downloads") }
        }

        // ---- Playlist section ----
        Item {
            id: playlistSection
            visible: root.showPlaylists
            x: 0
            y: nav.y + nav.height + 10
            width: island.width
            height: settingsDivider.y - y

            Rectangle { x: 21; width: island.width - 42; height: 1; color: Theme.hairline }

            Text {
                x: 21
                y: 29 - height / 2
                text: qsTr("Your Playlists")
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: Math.round(Theme.fontSmall + 1)
                font.weight: Font.Medium
            }

            Item {
                id: addButton
                x: island.width - 21 - width + 6
                y: 29 - height / 2
                width: 28
                height: 28

                Icon { anchors.centerIn: parent; name: "plus"; size: 18; color: Theme.accent }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: root.addPlaylistClicked() }
            }

            ListView {
                id: list
                x: 5
                y: 50
                width: Math.min(Theme.navItemWidth, island.width - 10)
                height: parent.height - 50 - 8
                clip: true
                spacing: 0
                model: root.playlists
                boundsBehavior: Flickable.StopAtBounds

                delegate: PlaylistRow {
                    required property int index
                    required property var model

                    width: list.width
                    title: model.title
                    subtitle: model.subtitle
                    cover: model.cover
                    icon: model.icon
                    onClicked: root.playlistClicked(index)
                }
            }
        }

        // ---- Settings pinned to the bottom ----
        Rectangle {
            id: settingsDivider
            x: 21
            y: island.height - 70
            width: island.width - 42
            height: 1
            color: Theme.hairline
        }

        NavItem {
            x: 5
            y: island.height - 39 - height / 2
            icon: "settings"
            text: qsTr("Settings")
            active: root.currentPage === "settings"
            onClicked: root.navigate("settings")
        }
    }
}
