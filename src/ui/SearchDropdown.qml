import QtQuick
import QtQuick.Window

// The panel under the search box. Three states, like a streaming app's search:
//   * box focused and empty  -> "Recent searches": the songs / videos picked before, with their picture;
//   * typing, answer not yet here -> a skeleton of grey rows with a shimmer sweeping over them;
//   * answer here -> a hint line (arrows to move, Enter to search), up to four completions of what was typed
//     (the typed part in bold), then the best results with picture, title, "Song - Artist" and a "+" that queues it.
// The text box keeps the keyboard focus; it calls move() / chooseCurrent() from its arrow and Enter keys.
Rectangle {
    id: root

    property string query: ""
    property bool searching: false
    property var results: []
    property var recents: []
    property bool opened: false

    signal itemChosen(var item)
    signal suggestionChosen(string text)
    signal itemQueued(var item)
    signal recentRemoved(var item)
    signal recentsCleared()

    readonly property string typed: query.trim()
    readonly property string stage: typed.length === 0 ? (recents.length > 0 ? "recent" : "none")
                                  : (results.length === 0 ? (searching ? "loading" : "empty") : "results")
    readonly property var rows: buildRows()
    property int current: -1

    // The room left under the search box (so the panel never hangs off the bottom of the window); the rows
    // scroll inside it when there are more than fit.
    readonly property real roomBelow: {
        const w = root.Window.window
        if (!w) return 560
        const top = root.mapToItem(null, 0, 0).y
        return Math.max(160, w.height - top - 16)
    }
    readonly property real maxHeight: Math.min(560, roomBelow)

    visible: opened && stage !== "none"
    height: Math.min(content.height + 16, maxHeight)
    clip: true
    radius: 18
    color: "#1A2023"
    border.width: 1
    border.color: "#2A3236"

    // ---- what the rows are ----
    function esc(s) { return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }
    function artistOf(item) {
        const s = item.subtitle || ""
        const i = s.indexOf("\u2022")
        return (i >= 0 ? s.substring(0, i) : s).trim()
    }
    function kindLabel(item) {
        switch (item.kind) {
        case "song": return qsTr("Song")
        case "video": return qsTr("Video")
        case "album": return qsTr("Album")
        case "artist": return qsTr("Artist")
        case "playlist": return qsTr("Playlist")
        }
        return ""
    }
    function describe(item) {
        const kind = kindLabel(item)
        const who = item.kind === "artist" ? "" : (item.subtitle || "")
        return kind.length > 0 && who.length > 0 ? kind + " \u2022 " + who : (kind.length > 0 ? kind : who)
    }
    function suggestionsFor(q) {
        const wanted = q.toLowerCase()
        const out = []
        const seen = {}
        function add(text) {
            const t = (text || "").trim()
            const k = t.toLowerCase()
            if (t.length === 0 || seen[k] || t.length > 60) return
            if (k.indexOf(wanted) !== 0) return          // completions begin with what was typed
            seen[k] = true
            out.push(t)
        }
        for (let i = 0; i < results.length && out.length < 4; ++i) add(artistOf(results[i]))
        for (let i = 0; i < results.length && out.length < 4; ++i) add(results[i].title)
        // Nothing completes it: offer the typed text itself, so there is always a way to search it.
        if (out.length === 0) out.push(q)
        return out
    }
    function buildRows() {
        const list = []
        if (stage === "recent") {
            for (let i = 0; i < recents.length; ++i) list.push({ type: "recent", item: recents[i] })
        } else if (stage === "results") {
            const s = suggestionsFor(typed)
            for (let i = 0; i < s.length; ++i) list.push({ type: "suggestion", text: s[i] })
            const n = Math.min(results.length, 12)
            for (let i = 0; i < n; ++i) list.push({ type: "item", item: results[i] })
        }
        return list
    }
    onRowsChanged: { current = -1; scroller.contentY = 0 }

    // Brings the row under the keyboard highlight into view (the rows are of two heights, so walk them).
    function ensureCurrentVisible() {
        if (current < 0 || current >= rows.length) return
        let top = headerBox.visible ? headerBox.height : 0
        for (let i = 0; i < current; ++i) top += rows[i].type === "suggestion" ? 46 : 60
        const bottom = top + (rows[current].type === "suggestion" ? 46 : 60)
        const view = scroller.height
        if (top < scroller.contentY) scroller.contentY = Math.max(0, top - 4)
        else if (bottom > scroller.contentY + view) scroller.contentY = Math.min(scroller.contentHeight - view, bottom - view + 4)
    }
    onCurrentChanged: ensureCurrentVisible()

    // ---- keyboard, driven by the search box ----
    function move(delta) {
        if (rows.length === 0) return
        current = current < 0 ? (delta > 0 ? 0 : rows.length - 1) : (current + delta + rows.length) % rows.length
    }
    // Returns true when a highlighted row took the Enter key.
    function chooseCurrent() {
        if (current < 0 || current >= rows.length) return false
        choose(rows[current])
        return true
    }
    function choose(row) {
        if (row.type === "suggestion") root.suggestionChosen(row.text)
        else root.itemChosen(row.item)
    }

    Flickable {
        id: scroller
        objectName: "scroller"
        x: 8
        y: 8
        width: parent.width - 16
        height: parent.height - 16
        contentWidth: width
        contentHeight: content.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        interactive: contentHeight > height
        flickDeceleration: 4200
        maximumFlickVelocity: 3200

        // The mouse wheel / touchpad: one notch is about two rows, smooth and clamped at both ends.
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (event) => {
                const dy = event.pixelDelta.y !== 0 ? event.pixelDelta.y : event.angleDelta.y / 120 * 96
                const max = Math.max(0, scroller.contentHeight - scroller.height)
                scroller.contentY = Math.max(0, Math.min(max, scroller.contentY - dy))
                event.accepted = true
            }
        }

        Column {
            id: content
            x: 0
            y: 0
            width: scroller.width - (thumb.visible ? 8 : 0)

            // -- header: recent searches (with Clear) or the key hints --
            Item {
                id: headerBox
                width: parent.width
                height: visible ? 34 : 0
                visible: root.stage === "recent" || root.stage === "results"

                Text {
                    visible: root.stage === "recent"
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Recent searches")
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }
                Text {
                    visible: root.stage === "recent"
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Clear")
                    color: clearHover.hovered ? Theme.textPrimary : Theme.textTertiary
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    HoverHandler { id: clearHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: root.recentsCleared() }
                }

                Row {
                    visible: root.stage === "results"
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Repeater {
                        model: ["arrowUp", "arrowDown"]
                        delegate: Rectangle {
                            required property string modelData
                            width: 24; height: 22; radius: 6
                            color: "transparent"; border.width: 1; border.color: "#3A4348"
                            Icon { anchors.centerIn: parent; name: modelData; size: 12; color: Theme.textSecondary }
                        }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Navigate"); color: Theme.textTertiary; font.family: Theme.fontFamily; font.pixelSize: 12 }
                }
                Row {
                    visible: root.stage === "results"
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Rectangle {
                        width: enterLabel.implicitWidth + 14; height: 22; radius: 6
                        color: "transparent"; border.width: 1; border.color: "#3A4348"
                        Text { id: enterLabel; anchors.centerIn: parent; text: qsTr("Enter"); color: Theme.textSecondary; font.family: Theme.fontFamily; font.pixelSize: 11 }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Search"); color: Theme.textTertiary; font.family: Theme.fontFamily; font.pixelSize: 12 }
                }
            }

            // -- the rows --
            Repeater {
                model: root.rows
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool isSuggestion: modelData.type === "suggestion"
                    readonly property bool selected: root.current === index || rowHover.hovered
                    property bool queued: false
                    width: content.width
                    height: isSuggestion ? 46 : 60

                    Rectangle {
                        anchors.fill: parent
                        radius: 12
                        color: row.selected ? "#2A3236" : "transparent"
                        Behavior on color { ColorAnimation { duration: 90 } }
                    }

                    // suggestion: magnifier in a dark disc, typed part bold
                    Rectangle {
                        visible: row.isSuggestion
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: 36; height: 36; radius: 18
                        color: "#222A2D"
                        Icon { anchors.centerIn: parent; name: "search"; size: 18; color: Theme.textSecondary }
                    }
                    Text {
                        visible: row.isSuggestion
                        x: 58
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - 14
                        elide: Text.ElideRight
                        textFormat: Text.StyledText
                        color: Theme.textSecondary
                        font.family: Theme.fontFamily
                        font.pixelSize: 15
                        text: {
                            if (!row.isSuggestion) return ""
                            const full = row.modelData.text
                            const n = Math.min(root.typed.length, full.length)
                            return "<font color=\"" + Theme.textPrimary + "\"><b>" + root.esc(full.substring(0, n)) + "</b></font>" + root.esc(full.substring(n))
                        }
                    }

                    // result / recent item
                    Cover {
                        id: art
                        visible: !row.isSuggestion
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: 44; height: 44
                        round: row.visible && !row.isSuggestion && row.modelData.item.kind === "artist" ? 50 : 10
                        source: row.isSuggestion ? "" : App.remote(row.modelData.item.thumb)
                    }
                    Column {
                        visible: !row.isSuggestion
                        x: 66
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - 56
                        spacing: 3
                        Text {
                            width: parent.width
                            text: row.isSuggestion ? "" : row.modelData.item.title
                            elide: Text.ElideRight
                            color: Theme.textPrimary
                            font.family: Theme.fontFamily
                            font.pixelSize: 15
                            font.weight: Font.Medium
                        }
                        Text {
                            width: parent.width
                            text: row.isSuggestion ? "" : root.describe(row.modelData.item)
                            elide: Text.ElideRight
                            color: Theme.textTertiary
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                        }
                    }

                    // right-hand button: remove (recent) or add to queue (result)
                    Rectangle {
                        visible: !row.isSuggestion && (row.modelData.type === "recent" || row.modelData.item.playable === true)
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        width: 30; height: 30; radius: 15
                        color: "transparent"
                        border.width: row.modelData.type === "recent" ? 0 : 1
                        border.color: row.queued ? Theme.accent : "#4A5358"
                        opacity: row.selected || row.queued ? 1 : 0.7
                        Icon {
                            anchors.centerIn: parent
                            name: row.modelData.type === "recent" ? "close" : (row.queued ? "check" : "plus")
                            size: 15
                            color: row.queued ? Theme.accent : Theme.textSecondary
                        }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                        TapHandler {
                            onTapped: {
                                if (row.modelData.type === "recent") {
                                    root.recentRemoved(row.modelData.item)
                                } else if (!row.queued) {
                                    row.queued = true
                                    root.itemQueued(row.modelData.item)
                                }
                            }
                        }
                    }

                    HoverHandler { id: rowHover }
                    TapHandler { onTapped: root.choose(row.modelData) }
                }
            }

            // -- loading: the shimmering skeleton --
            SkeletonRows {
                visible: root.stage === "loading"
                width: parent.width
                rows: 6
                height: visible ? rows * rowHeight : 0
                running: root.visible && root.stage === "loading"
            }

            // -- nothing found --
            Item {
                visible: root.stage === "empty"
                width: parent.width
                height: visible ? 78 : 0
                Text {
                    anchors.centerIn: parent
                    text: qsTr("No results for \u201c%1\u201d").arg(root.typed)
                    color: Theme.textTertiary
                    font.family: Theme.fontFamily
                    font.pixelSize: 14
                }
            }
        }
    }

    // A slim scroll bar that appears only while there is something to scroll to.
    Rectangle {
        id: thumb
        visible: scroller.contentHeight > scroller.height + 1
        x: root.width - width - 5
        width: 4
        radius: 2
        color: "#5A666B"
        opacity: scroller.moving || thumbHover.hovered ? 0.9 : 0.45
        height: Math.max(28, scroller.height * scroller.height / Math.max(1, scroller.contentHeight))
        y: scroller.contentHeight <= scroller.height ? scroller.y
           : scroller.y + (scroller.height - height) * scroller.contentY / (scroller.contentHeight - scroller.height)
        z: 6
        Behavior on opacity { NumberAnimation { duration: 120 } }
        HoverHandler { id: thumbHover }
    }

    // Fades in when it opens.
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 120 } }
}
