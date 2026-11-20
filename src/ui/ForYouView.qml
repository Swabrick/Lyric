import QtQuick
import Lyric.UI

// The For you screen, in order: a row of topic chips, then what you were watching, then one titled row per
// shelf of the feed (the feed's own order, so nothing moves around under you), then the rest as a grid.
// Pick a chip to see just that topic as a grid.
Item {
    id: root

    property var youtube
    property var video
    property string topic: ""                 // "" = everything, else a shelf's title

    signal activated(var item)
    signal hinted(var item)
    signal menuRequested(var item, real x, real y)

    // ---- what is shown: rows from the feed's shelves (each video once), and what is left over ----
    function build() {
        const seen = {}
        const rows = []
        const shelves = youtube ? youtube.youtubeShelves : []
        for (let i = 0; i < shelves.length; ++i) {
            const vids = []
            const items = shelves[i].items || []
            for (let j = 0; j < items.length; ++j) {
                const it = items[j]
                if (it.playable && it.videoId && !seen[it.videoId]) vids.push(it)
            }
            if (vids.length >= 3 && shelves[i].title) {
                for (const v of vids) seen[v.videoId] = true
                rows.push({ title: shelves[i].title, items: vids.slice(0, 18) })
            }
        }
        const rest = []
        const all = youtube ? youtube.videoCandidates() : []
        for (let k = 0; k < all.length; ++k) if (!seen[all[k].videoId]) rest.push(all[k])
        return { rows: rows, rest: rest }
    }
    readonly property var feed: build()
    readonly property var continueItems: {
        const list = video ? video.continueWatching : []
        const out = []
        for (let i = 0; i < list.length && out.length < 12; ++i) {
            const c = list[i]
            const left = Math.max(0, Math.round((c.duration - c.position) / 60))
            out.push({ path: c.path, title: c.title, subtitle: c.subtitle, thumb: c.thumb || "", fraction: c.fraction,
                       left: left > 0 ? qsTr("%1 min left").arg(left) : "", continueItem: true })
        }
        return out
    }
    readonly property var chips: {
        const out = [{ text: qsTr("All"), topic: "" }]
        for (let i = 0; i < feed.rows.length && out.length < 8; ++i) out.push({ text: feed.rows[i].title, topic: feed.rows[i].title })
        return out
    }
    readonly property int videoCount: {
        let n = feed.rest.length
        for (const r of feed.rows) n += r.items.length
        return n
    }
    readonly property var topicItems: {
        for (const r of feed.rows) if (r.title === topic) return r.items
        return []
    }
    // If the feed changes and the chosen topic is gone, show everything again.
    onFeedChanged: if (topic !== "" && topicItems.length === 0) topic = ""

    height: column.height

    Column {
        id: column
        width: parent.width
        spacing: 26

        // topic chips
        Flow {
            width: parent.width
            spacing: 8
            visible: root.chips.length > 1
            Repeater {
                model: root.chips
                delegate: Chip {
                    required property var modelData
                    text: modelData.text
                    selected: root.topic === modelData.topic
                    onClicked: root.topic = modelData.topic
                }
            }
        }

        // a chosen topic: just that, as a grid
        VideoGrid {
            visible: root.topic !== ""
            width: parent.width
            videos: root.topic !== "" ? root.topicItems : []
            onActivated: (item) => root.activated(item)
            onHinted: (item) => root.hinted(item)
            onMenuRequested: (item, x, y) => root.menuRequested(item, x, y)
        }

        // everything
        Column {
            width: parent.width
            spacing: 30
            visible: root.topic === ""

            VideoShelf {
                visible: root.continueItems.length > 0
                width: parent.width
                title: qsTr("Continue watching")
                items: root.continueItems
                continueRow: true
                onActivated: (item) => root.video.open(item.path)
            }
            Repeater {
                model: root.feed.rows
                delegate: VideoShelf {
                    required property var modelData
                    width: column.width
                    title: modelData.title
                    items: modelData.items
                    onActivated: (item) => root.activated(item)
                    onHinted: (item) => root.hinted(item)
                    onMenuRequested: (item, x, y) => root.menuRequested(item, x, y)
                }
            }
            Column {
                visible: root.feed.rest.length > 0
                width: parent.width
                spacing: 12
                Text {
                    text: root.feed.rows.length > 0 || root.continueItems.length > 0 ? qsTr("More to watch") : qsTr("For you")
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSection
                    font.weight: Font.Medium
                }
                VideoGrid {
                    width: parent.width
                    videos: root.feed.rest
                    onActivated: (item) => root.activated(item)
                    onHinted: (item) => root.hinted(item)
                    onMenuRequested: (item, x, y) => root.menuRequested(item, x, y)
                }
            }
        }
    }
}
