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

    // The drop-down under the search box (online search on Discover).
    property bool dropdownEnabled: false
    property bool dropdownSearching: false
    property var dropdownResults: []
    property var dropdownRecents: []
    property bool dismissed: false      // closed by Escape, an outside click or a choice; reopens on a click or when typing
    readonly property bool dropdownOpen: dropdownEnabled && mode === "search" && search.inputFocused && !dismissed

    // The search the user asked for with Enter (or by clicking a suggestion): the Discover page shows results only
    // for this. Typing something else (or clearing the box) cancels it. Picking a result from the drop-down never sets it.
    property string committedText: ""
    onSearchTextChanged: {
        dismissed = false
        if (committedText !== "" && searchText.trim() !== committedText)
            committedText = ""
    }

    // Asks for the search: the drop-down closes, the text stays, and the page shows the results.
    function commit(text) {
        committedText = String(text).trim()
        dismissed = true
    }
    // Closes the drop-down and empties the search box (a click outside, Escape, or a result was chosen).
    function closeSearch() {
        committedText = ""
        search.reset()
        dismissed = true
    }

    signal backClicked()
    signal searchAccepted()
    signal settingsClicked()
    signal profileClicked()
    signal itemChosen(var item)
    signal itemQueued(var item)
    signal recentRemoved(var item)
    signal recentsCleared()

    height: Theme.topBarHeight

    function focusSearch() { search.focusField() }

    // ---- Middle: the search box, centred in the bar ----
    SearchField {
        id: search
        visible: root.mode === "search"
        x: Math.round((root.width - width) / 2)
        y: 13
        width: Math.max(220, Math.min(root.searchMaxWidth, root.width - 2 * 190))
        onInputFocusedChanged: if (inputFocused) root.dismissed = false
        onClicked: root.dismissed = false
        onNavigate: (delta) => { if (root.dropdownOpen) dropdown.move(delta) }
        onEscaped: root.closeSearch()
        onAccepted: {
            if (root.dropdownOpen && dropdown.chooseCurrent()) return
            root.commit(search.text)
            root.searchAccepted()
        }
    }

    SearchDropdown {
        id: dropdown
        x: search.x
        y: search.y + search.height + 8
        width: search.width
        z: 50
        opened: root.dropdownOpen
        query: search.text
        searching: root.dropdownSearching
        results: root.dropdownResults
        recents: root.dropdownRecents
        // A result picked in the drop-down is played / opened; the box is emptied and the page stays as it was.
        onItemChosen: (item) => { root.itemChosen(item); root.closeSearch() }
        // A suggestion is a search: the text stays and the page shows its results.
        onSuggestionChosen: (text) => { search.text = text; root.commit(text); root.searchAccepted() }
        onItemQueued: (item) => root.itemQueued(item)
        onRecentRemoved: (item) => root.recentRemoved(item)
        onRecentsCleared: root.recentsCleared()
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

        // The "Now Playing" pill of the player screen: a small equaliser icon and the title.
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: pillRow.width + 28
            height: 36
            radius: 18
            color: Theme.pill
            border.width: 1
            border.color: Theme.panelBorder
            Row {
                id: pillRow
                anchors.centerIn: parent
                spacing: 8
                Icon { anchors.verticalCenter: parent.verticalCenter; name: "bars"; size: 16; color: Theme.textPrimary }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.title
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: Math.round(Theme.fontSmall + 1)
                    font.weight: Font.Medium
                }
            }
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
