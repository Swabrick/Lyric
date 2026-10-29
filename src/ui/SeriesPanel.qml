import QtQuick

// The Series screen: shows found in your video folders, then a show's seasons
// and episodes with missing episodes and quality problems flagged.
Item {
    id: root

    property string query: ""    // the search box: narrows the list of shows
    property var series          // SeriesController
    property var video           // VideoController
    property string openShow: ""
    property int seasonIndex: 0

    readonly property color warning: "#E0A458"
    readonly property bool hasFolders: series ? series.folders.length > 0 : false

    // Re-read the show when the scan or the watch state changes.
    readonly property var detail: {
        if (!series || openShow.length === 0)
            return ({})
        series.shows
        if (video)
            video.continueWatching
        return series.showDetail(openShow)
    }
    readonly property var seasons: detail.seasons ? detail.seasons : []
    readonly property var currentSeason: seasons.length > 0 ? seasons[Math.min(seasonIndex, seasons.length - 1)] : null

    onOpenShowChanged: seasonIndex = 0

    // ---------------------------------------------------------------- shows overview
    Item {
        id: overview
        anchors.fill: parent
        visible: root.openShow.length === 0

        Row {
            id: topRow
            width: parent.width
            height: 36
            spacing: 10
            Text {
                width: parent.width - addButton.width - rescanButton.width - 20
                anchors.verticalCenter: parent.verticalCenter
                text: root.series ? (root.series.scanning ? qsTr("Scanning… %1%").arg(Math.round(root.series.scanProgress * 100)) : root.series.summary) : ""
                elide: Text.ElideRight
                color: Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: 13
            }
            PillButton { id: addButton; text: qsTr("Add video folder"); icon: "folder"; primary: !root.hasFolders; onClicked: App.addSeriesFolder() }
            PillButton { id: rescanButton; text: qsTr("Rescan"); visible: root.hasFolders; enabled: root.series && !root.series.scanning; onClicked: root.series.rescan() }
        }
        Rectangle {
            visible: root.series && root.series.scanning
            y: topRow.height + 2
            width: parent.width * (root.series ? root.series.scanProgress : 0)
            height: 2
            radius: 1
            color: Theme.accentBright
        }

        // Continue watching
        Column {
            id: continueSection
            y: topRow.height + 14
            width: parent.width
            spacing: 8
            visible: root.video && root.video.continueWatching.length > 0
            height: visible ? implicitHeight : 0
            Text {
                text: qsTr("Continue watching")
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSection
            }
            ListView {
                width: parent.width
                height: 92
                orientation: ListView.Horizontal
                spacing: 12
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: root.video ? root.video.continueWatching : []
                delegate: ContinueCard {
                    required property var modelData
                    title: modelData.title
                    subtitle: modelData.subtitle
                    fraction: modelData.fraction
                    position: modelData.position
                    duration: modelData.duration
                    onClicked: root.series.playEpisode(modelData.path)
                }
            }
        }

        ListView {
            id: showList
            y: continueSection.y + continueSection.height + (continueSection.visible ? 16 : 0)
            width: parent.width
            height: parent.height - y
            clip: true
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            model: {
                const shows = root.series ? root.series.shows : []
                const q = root.query.trim().toLowerCase()
                return q.length === 0 ? shows : shows.filter(s => String(s.name).toLowerCase().indexOf(q) >= 0)
            }
            header: Text {
                height: 30
                visible: showList.count > 0
                text: qsTr("Shows")
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSection
            }
            delegate: Rectangle {
                id: card
                required property var modelData
                width: showList.width
                height: 64
                radius: Theme.rowRadius
                color: hover.hovered ? Qt.rgba(1, 1, 1, 0.05) : "transparent"
                Behavior on color { ColorAnimation { duration: Theme.hoverMs } }

                Column {
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 220
                    spacing: 4
                    Text {
                        width: parent.width
                        text: card.modelData.name
                        elide: Text.ElideRight
                        color: Theme.textPrimary
                        font.family: Theme.fontFamily
                        font.pixelSize: 14
                        font.weight: Font.Medium
                    }
                    Row {
                        spacing: 10
                        Text {
                            text: qsTr("%n season(s)", "", card.modelData.seasons) + " · " + qsTr("%n episode(s)", "", card.modelData.episodes)
                            color: Theme.textTertiary
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                        }
                        Text {
                            visible: card.modelData.missing > 0
                            text: "⚠ " + qsTr("%1 missing").arg(card.modelData.missing)
                            color: root.warning
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                        }
                        Text {
                            visible: card.modelData.anomalies > 0
                            text: "⚠ " + qsTr("%n quality warning(s)", "", card.modelData.anomalies)
                            color: root.warning
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                        }
                    }
                }
                PillButton {
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    text: card.modelData.resumePath.length > 0 ? qsTr("Continue") : qsTr("Play")
                    primary: true
                    onClicked: root.series.playShow(card.modelData.name)
                }
                HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: root.openShow = card.modelData.name }
            }
            footer: Item {
                width: showList.width
                height: root.hasFolders ? foldersColumn.height + 24 : 0
                Column {
                    id: foldersColumn
                    y: 20
                    width: parent.width
                    spacing: 6
                    visible: root.hasFolders
                    Text {
                        text: qsTr("Video folders")
                        color: Theme.textTertiary
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                    }
                    Repeater {
                        model: root.series ? root.series.folders : []
                        delegate: Row {
                            required property string modelData
                            spacing: 8
                            Icon { anchors.verticalCenter: parent.verticalCenter; name: "folder"; size: 14; color: Theme.textTertiary }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, showList.width - 60)
                                text: modelData
                                elide: Text.ElideMiddle
                                color: Theme.textSecondary
                                font.family: Theme.fontFamily
                                font.pixelSize: 12
                            }
                            Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: "trash"
                                size: 14
                                color: trashHover.hovered ? Theme.accentBright : Theme.textTertiary
                                HoverHandler { id: trashHover; cursorShape: Qt.PointingHandCursor }
                                TapHandler { onTapped: root.series.removeFolder(modelData) }
                            }
                        }
                    }
                }
            }
        }

        EmptyState {
            anchors.centerIn: parent
            visible: showList.count === 0 && !(root.series && root.series.scanning)
            icon: "playlists"
            title: root.hasFolders ? qsTr("No episodes found") : qsTr("No shows yet")
            message: root.hasFolders ? qsTr("Lyric understands names like Show.S01E05.mkv, Show 1x05 and [Group] Show - 05.")
                                     : qsTr("Add the folder where your shows live. Missing episodes and quality differences are flagged for you.")
        }
    }

    // ---------------------------------------------------------------- one show
    Item {
        id: detailView
        anchors.fill: parent
        visible: root.openShow.length > 0

        Row {
            id: detailHeader
            width: parent.width
            height: 40
            spacing: 12
            Row {
                id: backLink
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Icon { anchors.verticalCenter: parent.verticalCenter; name: "arrowLeft"; size: 18; color: backHover.hovered ? Theme.accentBright : Theme.textSecondary }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Shows")
                    color: backHover.hovered ? Theme.accentBright : Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: 13
                }
                HoverHandler { id: backHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: root.openShow = "" }
            }
            Text {
                width: parent.width - backLink.width - playShow.width - 36
                anchors.verticalCenter: parent.verticalCenter
                text: root.openShow
                elide: Text.ElideRight
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 20
            }
            PillButton { id: playShow; text: qsTr("Play"); icon: "play"; primary: true; onClicked: root.series.playShow(root.openShow) }
        }

        Row {
            id: seasonChips
            y: detailHeader.height + 10
            spacing: 8
            Repeater {
                model: root.seasons
                delegate: Chip {
                    required property var modelData
                    required property int index
                    text: modelData.title + (modelData.missingText.length > 0 || modelData.anomalyCount > 0 ? "  ⚠" : "")
                    selected: root.seasonIndex === index
                    onClicked: root.seasonIndex = index
                }
            }
        }

        // The season's own warnings.
        Text {
            id: seasonNote
            y: seasonChips.y + seasonChips.height + 10
            width: parent.width
            visible: root.currentSeason !== null && (root.currentSeason.missingText.length > 0 || root.currentSeason.anomalyCount > 0)
            wrapMode: Text.WordWrap
            color: root.warning
            font.family: Theme.fontFamily
            font.pixelSize: 12
            text: {
                if (!root.currentSeason)
                    return ""
                const parts = []
                if (root.currentSeason.missingText.length > 0)
                    parts.push(qsTr("Missing: %1").arg(root.currentSeason.missingText))
                if (root.currentSeason.anomalyCount > 0)
                    parts.push(qsTr("%n episode(s) differ in quality from the rest of the season", "", root.currentSeason.anomalyCount))
                return "⚠ " + parts.join("   ·   ")
            }
        }

        ListView {
            id: episodeList
            y: seasonNote.y + (seasonNote.visible ? seasonNote.height + 10 : 0)
            width: parent.width
            height: parent.height - y
            clip: true
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            model: root.currentSeason ? root.currentSeason.rows : []
            delegate: Item {
                id: entry
                required property var modelData
                width: episodeList.width
                height: modelData.kind === "gap" ? 38 : 58

                EpisodeRow {
                    anchors.fill: parent
                    visible: entry.modelData.kind === "episode"
                    label: entry.modelData.label || ""
                    fileName: entry.modelData.fileName || ""
                    badges: entry.modelData.badges || []
                    problems: entry.modelData.problems || []
                    badgeFlags: entry.modelData.badgeFlags || []
                    unreadable: entry.modelData.unreadable || false
                    fraction: entry.modelData.fraction || 0
                    onPlayClicked: root.series.playEpisode(entry.modelData.path)
                }
                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 3
                    anchors.bottomMargin: 3
                    visible: entry.modelData.kind === "gap"
                    radius: 8
                    color: Qt.rgba(0.88, 0.64, 0.35, 0.08)
                    border.width: 1
                    border.color: Qt.rgba(0.88, 0.64, 0.35, 0.45)
                    Text {
                        x: 14
                        anchors.verticalCenter: parent.verticalCenter
                        text: "⚠  " + (entry.modelData.text || "")
                        color: root.warning
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                    }
                }
            }
        }
    }
}
