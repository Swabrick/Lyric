import QtQuick

// The strip above the page: search box (or Back + title on the Now Playing
// screen) on the left; screen/settings shortcuts, profile and its menu
// arrow on the right.
Item {
    id: root

    // "search": the normal bar.  "nowPlaying": back button + title.
    property string mode: "search"
    property string title: qsTr("Now Playing")
    property real searchMaxWidth: 480
    property alias searchText: search.text
    property alias placeholder: search.placeholder
    readonly property bool searchFocused: search.inputFocused
    property string profileName: ""
    property url profilePicture: ""

    signal backClicked()
    signal searchAccepted()
    signal settingsClicked()
    signal profileClicked()

    height: Theme.topBarHeight

    function focusSearch() { search.focusField() }

    // ---- Left ----
    SearchField {
        id: search
        visible: root.mode === "search"
        x: 0
        y: 13
        width: Math.min(root.searchMaxWidth, root.width * 0.5)
        onAccepted: root.searchAccepted()
    }

    Row {
        visible: root.mode === "nowPlaying"
        x: 0
        y: 13
        spacing: 10

        Rectangle {
            width: 36
            height: 36
            radius: 18
            color: backHover.hovered ? Theme.pillHover : Theme.pill
            Behavior on color { ColorAnimation { duration: Theme.hoverMs } }

            Icon { anchors.centerIn: parent; name: "arrowLeft"; size: 18; color: Theme.textPrimary }
            HoverHandler { id: backHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.backClicked() }
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: root.title
            color: Theme.textSecondary
            font.family: Theme.fontFamily
            font.pixelSize: Math.round(Theme.fontSmall + 0.5)
        }
    }

    // ---- Right ----
    Row {
        anchors.right: parent.right
        anchors.rightMargin: 12
        y: 13
        height: 36
        spacing: 14

        Item {
            visible: root.mode === "nowPlaying"
            width: 24
            height: parent.height
            Icon { anchors.centerIn: parent; name: "screen"; size: 18; color: Theme.textSecondary }
        }

        Item {
            visible: root.mode === "nowPlaying"
            width: 24
            height: parent.height
            Icon { anchors.centerIn: parent; name: "settings"; size: 18; color: Theme.textSecondary }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.settingsClicked() }
        }

        Item {
            width: avatar.width + 8 + 20
            height: parent.height

            Avatar {
                id: avatar
                anchors.verticalCenter: parent.verticalCenter
                size: 32
                name: root.profileName
                source: root.profilePicture
            }
            Icon {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                name: "chevronDown"
                size: 18
                color: Theme.textPrimary
            }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.profileClicked() }
        }
    }
}
