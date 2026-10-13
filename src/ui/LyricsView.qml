import QtQuick

// The lyrics block. Synced lyrics scroll so the current line sits in the
// middle, bright, with the lines around it fading away; plain lyrics are a
// normal scrolling list.
Item {
    id: root

    property var player
    property real u: 1                       // size scale (see NowPlayingCard)
    readonly property real lineHeight: 38 * u
    // The current line stays this far from the top (the design shows one line above it).
    readonly property real anchorY: 68 * u
    readonly property bool synced: player ? player.lyrics.synced : false
    readonly property bool hasLyrics: player ? player.lyrics.hasLyrics : false

    Text {
        visible: !root.hasLyrics
        anchors.centerIn: parent
        text: qsTr("No lyrics for this track")
        color: Theme.textTertiary
        font.family: Theme.fontFamily
        font.pixelSize: Math.round(13 * root.u)
    }

    ListView {
        id: list
        visible: root.hasLyrics
        anchors.fill: parent
        clip: true
        interactive: !root.synced
        model: root.player ? root.player.lyrics : null
        boundsBehavior: Flickable.StopAtBounds
        currentIndex: root.synced && root.player ? root.player.lyricIndex : -1

        // Keep the current line at a fixed spot; a taller view shows more lines below it.
        highlightRangeMode: root.synced ? ListView.StrictlyEnforceRange : ListView.NoHighlightRange
        preferredHighlightBegin: root.anchorY - root.lineHeight / 2
        preferredHighlightEnd: root.anchorY + root.lineHeight / 2
        highlightMoveDuration: 380
        highlightMoveVelocity: -1
        // Room above the first and below the last line so they can reach the middle.
        header: Item { width: 1; height: root.synced ? root.anchorY - root.lineHeight / 2 : 0 }
        footer: Item { width: 1; height: root.synced ? list.height - root.anchorY - root.lineHeight / 2 : 0 }

        delegate: Item {
            id: line
            required property int index
            required property var model

            width: list.width
            height: model.text.length > 0 || !root.synced ? root.lineHeight : root.lineHeight

            readonly property int distance: root.synced ? Math.abs(index - list.currentIndex) : 0
            readonly property bool isCurrent: root.synced && index === list.currentIndex

            Text {
                anchors.fill: parent
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                leftPadding: 24 * root.u
                rightPadding: 24 * root.u
                text: line.model.text
                color: line.isCurrent || !root.synced ? Theme.textPrimary : Theme.textSecondary
                opacity: root.synced ? (line.isCurrent ? 1 : Math.max(0.1, 0.62 - 0.2 * (line.distance - 1))) : 0.9
                font.family: Theme.fontFamily
                font.pixelSize: Math.round((line.isCurrent ? 22 : 17) * root.u)
                font.weight: line.isCurrent ? Font.Medium : Font.Normal

                Behavior on opacity { NumberAnimation { duration: 260 } }
                Behavior on font.pixelSize { NumberAnimation { duration: 200 } }
            }

            // Tap a line of synced lyrics to jump to it.
            TapHandler {
                enabled: root.synced && line.model.time >= 0
                onTapped: root.player.seek(line.model.time)
            }
        }
    }
}
